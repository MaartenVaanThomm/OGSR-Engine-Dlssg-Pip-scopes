#pragma once

// r5_native_forward.h - N7 M4 native priority-one Vertex forward pass.
//
// Author - DeepSeek V4.1 Flash (OpenCode Go).
//
// Header-only D3D12 pass over the frozen level_forward stream. One shared
// ForwardPass owns the root signature, compiled strict O3 SM5 shaders and
// PSO, and is reset only on idle drain/reset. Per-view per-retired-slot
// Target owns the tight posted-draw receipt rows. Only Kind::Vertex draws are
// issued, in original stream order with original ordinals; Kind::Water is
// explicitly deferred (ordinal gaps preserved) for a later shader task.
// Normal VB/IB ranges come from levelLookup, base images from textureLookup
// and the two descriptor heaps plus level sampler from textureTables.
// b0 is root constants (44 words, <= 60), t0/s0 are pixel descriptor tables.
// Scene enters and exits RENDER_TARGET, camera depth stays DEPTH_WRITE; the
// caller restores deferred state after the following particle pass.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "../../Include/level_forward.h"
#include "../../Include/level_forward_shader.h"
#include "../../Include/level_view.h"
#include "r5_native_level.h"
#include "r5_native_textures.h"

namespace r5::native
{

class ForwardPass
{
public:
    static constexpr UINT kRootWords = 44;
    static constexpr UINT kReceiptWords = 14u;
    static constexpr std::size_t kReceiptRowBytes =
        kReceiptWords * sizeof(std::uint32_t);
    static_assert(kRootWords <= 60u,
        "forward root constants must stay within sixty words");
    static_assert(kReceiptRowBytes == 56u,
        "forward receipt rows must stay 56 bytes");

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
            issued_.clear();
            generation_ = 0;
            prepared_ = false;
        }

        HRESULT prepare(const level_forward::Stream& stream) noexcept
        {
            reset();
            if (!stream.active || stream.generation == 0 ||
                stream.draws.size() > level_forward::kMaxDraws)
            {
                return E_INVALIDARG;
            }
            try
            {
                issued_.reserve(stream.draws.size());
            }
            catch (...)
            {
                reset();
                return E_OUTOFMEMORY;
            }
            generation_ = stream.generation;
            prepared_ = true;
            return S_OK;
        }

        bool prepared() const noexcept { return prepared_; }
        std::uint32_t generation() const noexcept { return generation_; }
        void clearIssued() noexcept { issued_.clear(); }
        std::vector<level_forward::Draw>& issued() noexcept
        {
            return issued_;
        }
        const std::vector<level_forward::Draw>& issued() const noexcept
        {
            return issued_;
        }

    private:
        friend class ForwardPass;
        std::vector<level_forward::Draw> issued_;
        std::uint32_t generation_ = 0;
        bool prepared_ = false;
    };

    ForwardPass() = default;
    ForwardPass(const ForwardPass&) = delete;
    ForwardPass& operator=(const ForwardPass&) = delete;
    ~ForwardPass() = default;

    static bool streamGate(const level_view::View& view) noexcept
    {
        if (!level_forward::validate(view.forward,
                level_catalog::instance(), level_texture::instance()))
        {
            return false;
        }
        if (view.forward.active != view.particles.active)
            return false;
        if (view.forward.active &&
            view.forward.generation != view.particles.generation)
        {
            return false;
        }
        return true;
    }

    static bool buildConstants(const level_view::View& view,
        level_forward_shader::Constants& out) noexcept
    {
        level_forward_shader::Constants constants{};
        if (!fogPlane(view, constants.fogPlane))
            return false;
        for (float value : view.forward.ambient)
        {
            if (!std::isfinite(value))
                return false;
        }
        for (float value : view.forward.hemi)
        {
            if (!std::isfinite(value))
                return false;
        }
        for (float value : view.forward.sunDirection)
        {
            if (!std::isfinite(value))
                return false;
        }
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            const float sun = view.direct.sun[axis];
            const float fog = view.atmosphere.fog[axis];
            if (!std::isfinite(sun) || !std::isfinite(fog))
                return false;
            constants.sunColor[axis] = sun;
            constants.fogColor[axis] = fog;
        }
        std::memcpy(constants.viewProjection, view.viewProjection,
            sizeof constants.viewProjection);
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            constants.ambient[axis] = view.forward.ambient[axis];
            constants.hemi[axis] = view.forward.hemi[axis];
            constants.sunDirection[axis] = view.forward.sunDirection[axis];
        }
        constants.flags[0] = view.forward.heightFog ? 1.0f : 0.0f;
        out = constants;
        return true;
    }

    static bool validateView(const level_view::View& view) noexcept
    {
        if (!streamGate(view))
            return false;
        if (view.forward.active)
        {
            level_forward_shader::Constants constants{};
            if (!buildConstants(view, constants))
                return false;
        }
        return true;
    }

    HRESULT prepare(ID3D12Device* device) noexcept
    {
        if (device == nullptr)
            return E_INVALIDARG;
        if (ready_)
            return device_ == device ? S_OK : E_UNEXPECTED;
        try
        {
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
            hr = createPso(device, vs.Get(), ps.Get());
            if (FAILED(hr))
                return fail(hr);
            vs_ = std::move(vs);
            ps_ = std::move(ps);
            device_ = device;
            ready_ = true;
            return S_OK;
        }
        catch (...)
        {
            return fail(E_FAIL);
        }
    }

    HRESULT record(ID3D12GraphicsCommandList* list,
        const level_view::View& view, Target& target,
        D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv,
        D3D12_CPU_DESCRIPTOR_HANDLE cameraDsv,
        const D3D12_VIEWPORT& viewport,
        const D3D12_RECT& scissor) noexcept
    {
        target.clearIssued();
        if (list == nullptr || sceneRtv.ptr == 0 || cameraDsv.ptr == 0)
            return E_INVALIDARG;
        if (!ready_ || device_ == nullptr || !root_ || !pso_)
            return E_UNEXPECTED;
        if (viewport.Width <= 0.0f || viewport.Height <= 0.0f ||
            scissor.right <= scissor.left ||
            scissor.bottom <= scissor.top)
        {
            return E_INVALIDARG;
        }
        if (!view.forward.active || !streamGate(view))
            return E_INVALIDARG;
        if (!target.prepared() ||
            target.generation() != view.forward.generation)
        {
            return E_UNEXPECTED;
        }
        level_forward_shader::Constants constants{};
        if (!buildConstants(view, constants))
            return E_INVALIDARG;

        try
        {
            ID3D12DescriptorHeap* srvHeap = nullptr;
            ID3D12DescriptorHeap* samplerHeap = nullptr;
            HRESULT hr = textureTables(&srvHeap, &samplerHeap);
            if (FAILED(hr))
                return hr;
            if (srvHeap == nullptr || samplerHeap == nullptr ||
                srvHeap->GetDesc().Type !=
                    D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
                samplerHeap->GetDesc().Type !=
                    D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER ||
                srvHeap->GetDesc().NumDescriptors == 0 ||
                samplerHeap->GetDesc().NumDescriptors == 0 ||
                !(srvHeap->GetDesc().Flags &
                    D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) ||
                !(samplerHeap->GetDesc().Flags &
                    D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
            {
                return E_UNEXPECTED;
            }
            const D3D12_GPU_DESCRIPTOR_HANDLE samplerTable =
                samplerHeap->GetGPUDescriptorHandleForHeapStart();
            if (samplerTable.ptr == 0)
                return E_UNEXPECTED;

            struct PreparedDraw
            {
                const level_forward::Draw* draw = nullptr;
                ID3D12Resource* vertex = nullptr;
                ID3D12Resource* indexBuffer = nullptr;
                UINT64 vertexBytes = 0;
                UINT64 indexBytes = 0;
                D3D12_GPU_DESCRIPTOR_HANDLE texture{};
            };
            std::vector<PreparedDraw> prepared;
            prepared.reserve(view.forward.draws.size());

            for (const level_forward::Draw& draw : view.forward.draws)
            {
                // Kind::Water is explicitly deferred here; preserving the
                // original ordinals leaves the future insertion point in this
                // same loop without renumbering any issued receipt row.
                if (draw.kind == level_forward::Kind::Water)
                    continue;
                if (draw.kind != level_forward::Kind::Vertex)
                    return E_INVALIDARG;
                const level_wallmark::Draw& geometry = draw.geometry;
                if (geometry.stride != level_forward::kStride ||
                    geometry.uvOffset != level_forward::kUvOffset ||
                    geometry.vertexCount == 0 || geometry.indexCount == 0 ||
                    (geometry.indexCount % 3u) != 0u ||
                    geometry.baseVertex >
                        static_cast<std::uint32_t>(
                            (std::numeric_limits<INT>::max)()))
                {
                    return E_INVALIDARG;
                }

                ID3D12Resource* vertex = nullptr;
                ID3D12Resource* indexBuffer = nullptr;
                UINT64 vertexBytes = 0;
                UINT64 indexBytes = 0;
                hr = levelLookup(false, false, geometry.vb,
                    &vertex, &vertexBytes);
                if (FAILED(hr))
                    return hr;
                hr = levelLookup(false, true, geometry.ib,
                    &indexBuffer, &indexBytes);
                if (FAILED(hr))
                    return hr;
                if (vertex == nullptr || indexBuffer == nullptr ||
                    vertexBytes == 0 || indexBytes == 0 ||
                    vertexBytes > UINT_MAX || indexBytes > UINT_MAX)
                {
                    return E_INVALIDARG;
                }
                const UINT64 vertexEnd =
                    static_cast<UINT64>(geometry.baseVertex) +
                    geometry.vertexCount;
                const UINT64 indexEnd =
                    static_cast<UINT64>(geometry.firstIndex) +
                    geometry.indexCount;
                if (vertexEnd >
                        vertexBytes / geometry.stride ||
                    indexEnd >
                        indexBytes / sizeof(std::uint16_t))
                {
                    return E_INVALIDARG;
                }

                ID3D12Resource* image = nullptr;
                D3D12_SHADER_RESOURCE_VIEW_DESC imageDesc{};
                D3D12_CPU_DESCRIPTOR_HANDLE imageCpu{};
                D3D12_GPU_DESCRIPTOR_HANDLE imageGpu{};
                hr = textureLookup(geometry.image, &image, &imageDesc,
                    &imageCpu, &imageGpu);
                if (FAILED(hr))
                    return hr;
                if (image == nullptr || imageCpu.ptr == 0 ||
                    imageGpu.ptr == 0 ||
                    imageDesc.Format == DXGI_FORMAT_UNKNOWN ||
                    imageDesc.ViewDimension !=
                        D3D12_SRV_DIMENSION_TEXTURE2D)
                {
                    return E_UNEXPECTED;
                }
                const D3D12_RESOURCE_DESC imageResourceDesc =
                    image->GetDesc();
                if (imageResourceDesc.Dimension !=
                        D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                    imageResourceDesc.DepthOrArraySize != 1 ||
                    imageResourceDesc.MipLevels == 0 ||
                    imageResourceDesc.Format != imageDesc.Format ||
                    (imageResourceDesc.Flags &
                        D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
                {
                    return E_UNEXPECTED;
                }

                PreparedDraw entry{};
                entry.draw = &draw;
                entry.vertex = vertex;
                entry.indexBuffer = indexBuffer;
                entry.vertexBytes = vertexBytes;
                entry.indexBytes = indexBytes;
                entry.texture = imageGpu;
                prepared.push_back(entry);
            }

            if (prepared.empty())
                return S_OK;

            ID3D12DescriptorHeap* heaps[2] = { srvHeap, samplerHeap };
            list->SetDescriptorHeaps(2, heaps);
            list->SetGraphicsRootSignature(root_.Get());
            list->SetPipelineState(pso_.Get());
            list->SetGraphicsRoot32BitConstants(
                0, kRootWords, &constants, 0);
            list->SetGraphicsRootDescriptorTable(2, samplerTable);
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(
                D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->OMSetRenderTargets(1, &sceneRtv, FALSE, &cameraDsv);

            for (const PreparedDraw& entry : prepared)
            {
                const level_forward::Draw& draw = *entry.draw;
                if (draw.kind != level_forward::Kind::Vertex)
                    return E_UNEXPECTED;
                D3D12_VERTEX_BUFFER_VIEW vb{};
                vb.BufferLocation = entry.vertex->GetGPUVirtualAddress();
                vb.SizeInBytes = static_cast<UINT>(entry.vertexBytes);
                vb.StrideInBytes = draw.geometry.stride;
                D3D12_INDEX_BUFFER_VIEW ib{};
                ib.BufferLocation =
                    entry.indexBuffer->GetGPUVirtualAddress();
                ib.SizeInBytes = static_cast<UINT>(entry.indexBytes);
                ib.Format = DXGI_FORMAT_R16_UINT;
                list->SetGraphicsRootDescriptorTable(1, entry.texture);
                list->IASetVertexBuffers(0, 1, &vb);
                list->IASetIndexBuffer(&ib);
                list->DrawIndexedInstanced(draw.geometry.indexCount, 1,
                    draw.geometry.firstIndex,
                    static_cast<INT>(draw.geometry.baseVertex), 0);
                target.issued_.push_back(draw);
            }
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    static bool verifyReceipt(const Target& target,
        const level_forward::Stream& stream) noexcept
    {
        if (!stream.active ||
            !level_forward::validate(stream,
                level_catalog::instance(), level_texture::instance()))
        {
            return false;
        }
        if (!target.prepared() ||
            target.generation() != stream.generation)
        {
            return false;
        }
        const std::vector<level_forward::Draw>& rows = target.issued();
        std::size_t index = 0;
        for (const level_forward::Draw& draw : stream.draws)
        {
            if (draw.kind == level_forward::Kind::Water)
                continue;
            if (draw.kind != level_forward::Kind::Vertex)
                return false;
            if (index >= rows.size() || !sameDraw(rows[index], draw))
                return false;
            ++index;
        }
        return index == rows.size();
    }

    static std::string receipt(const Target& target)
    {
        std::string bytes;
        bytes.reserve(target.issued().size() * kReceiptRowBytes);
        for (const level_forward::Draw& draw : target.issued())
        {
            const level_wallmark::Draw& geometry = draw.geometry;
            const std::uint32_t row[kReceiptWords] = {
                geometry.ordinal,
                static_cast<std::uint32_t>(draw.kind),
                geometry.visual,
                geometry.material,
                geometry.vb,
                geometry.ib,
                geometry.stride,
                geometry.baseVertex,
                geometry.vertexCount,
                geometry.firstIndex,
                geometry.indexCount,
                geometry.image,
                geometry.uvOffset,
                static_cast<std::uint32_t>(geometry.lod),
            };
            for (std::uint32_t word : row)
                appendLe32(bytes, word);
        }
        return bytes;
    }

    void reset() noexcept
    {
        pso_.Reset();
        root_.Reset();
        vs_.Reset();
        ps_.Reset();
        device_ = nullptr;
        ready_ = false;
    }

private:
    static bool fogPlane(const level_view::View& view,
        float out[4]) noexcept
    {
        const float fogNear = view.atmosphere.fogNear;
        const float fogFar = view.atmosphere.fogFar;
        if (!std::isfinite(fogNear) || !std::isfinite(fogFar) ||
            fogNear < 0.0f || !(fogFar > fogNear))
        {
            return false;
        }
        for (float value : view.viewProjection)
            if (!std::isfinite(value))
                return false;
        const float* const m = view.viewProjection;
        float px = -(m[3] + m[2]);
        float py = -(m[7] + m[6]);
        float pz = -(m[11] + m[10]);
        float pw = -(m[15] + m[14]);
        if (!std::isfinite(px) || !std::isfinite(py) ||
            !std::isfinite(pz) || !std::isfinite(pw))
        {
            return false;
        }
        const float length2 = px * px + py * py + pz * pz;
        if (!std::isfinite(length2) || !(length2 > 0.0f))
            return false;
        const float denominator = -1.0f / std::sqrt(length2);
        if (!std::isfinite(denominator))
            return false;
        px *= denominator;
        py *= denominator;
        pz *= denominator;
        pw *= denominator;
        const float A = fogNear;
        const float range = fogFar - A;
        if (!std::isfinite(range) || !(range > 0.0f))
            return false;
        const float B = 1.0f / range;
        if (!std::isfinite(B))
            return false;
        const float result[4] = {
            -px * B, -py * B, -pz * B, 1.0f - (pw - A) * B,
        };
        for (float value : result)
            if (!std::isfinite(value))
                return false;
        for (std::size_t i = 0; i < 4; ++i)
            out[i] = result[i];
        return true;
    }

    static bool sameDraw(const level_forward::Draw& a,
        const level_forward::Draw& b) noexcept
    {
        const level_wallmark::Draw& x = a.geometry;
        const level_wallmark::Draw& y = b.geometry;
        return a.kind == level_forward::Kind::Vertex &&
            b.kind == level_forward::Kind::Vertex &&
            x.ordinal == y.ordinal && x.visual == y.visual &&
            x.material == y.material && x.vb == y.vb && x.ib == y.ib &&
            x.stride == y.stride && x.baseVertex == y.baseVertex &&
            x.vertexCount == y.vertexCount &&
            x.firstIndex == y.firstIndex && x.indexCount == y.indexCount &&
            x.image == y.image && x.uvOffset == y.uvOffset &&
            x.distance2 == y.distance2 && x.lod == y.lod;
    }

    static void appendLe32(std::string& bytes, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
        {
            bytes.push_back(static_cast<char>(
                (value >> shift) & 0xffu));
        }
    }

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
        const HRESULT hr = D3DCompile(level_forward_shader::source,
            sizeof(level_forward_shader::source) - 1,
            "level_forward_shader.h", nullptr, nullptr, entry, profile,
            flags, 0, &out, &errors);
        if (FAILED(hr) || !out || out->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    static bool hasSemantic(ID3D12ShaderReflection* reflection,
        bool input, const char* semantic, UINT semanticIndex) noexcept
    {
        if (reflection == nullptr || semantic == nullptr)
            return false;
        D3D12_SHADER_DESC shader{};
        if (FAILED(reflection->GetDesc(&shader)))
            return false;
        const UINT count = input ? shader.InputParameters
                                 : shader.OutputParameters;
        for (UINT i = 0; i < count; ++i)
        {
            D3D12_SIGNATURE_PARAMETER_DESC param{};
            const HRESULT hr = input
                ? reflection->GetInputParameterDesc(i, &param)
                : reflection->GetOutputParameterDesc(i, &param);
            if (FAILED(hr) || param.SemanticName == nullptr)
                return false;
            if (std::strcmp(param.SemanticName, semantic) == 0 &&
                param.SemanticIndex == semanticIndex)
            {
                return true;
            }
        }
        return false;
    }

    static bool singleTarget0(
        ID3D12ShaderReflection* reflection) noexcept
    {
        if (reflection == nullptr)
            return false;
        D3D12_SHADER_DESC shader{};
        if (FAILED(reflection->GetDesc(&shader)))
            return false;
        if (shader.OutputParameters != 1)
            return false;
        D3D12_SIGNATURE_PARAMETER_DESC param{};
        if (FAILED(reflection->GetOutputParameterDesc(0, &param)) ||
            param.SemanticName == nullptr)
        {
            return false;
        }
        return std::strcmp(param.SemanticName, "SV_Target") == 0 &&
            param.SemanticIndex == 0 && param.Register == 0;
    }

    static HRESULT checkForwardBuffer(
        ID3D12ShaderReflection* reflection, bool requireAllVariables)
    {
        ID3D12ShaderReflectionConstantBuffer* buffer =
            reflection->GetConstantBufferByName("ForwardConstants");
        if (buffer == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC bufferDesc{};
        if (FAILED(buffer->GetDesc(&bufferDesc)) ||
            bufferDesc.Size != sizeof(level_forward_shader::Constants))
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (requireAllVariables)
        {
            if (bufferDesc.Variables != 8u)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            static const char* const names[8] = {
                "viewProjection", "ambient", "hemi", "sunDirection",
                "sunColor", "fogPlane", "fogColor", "flags",
            };
            static const UINT offsets[8] = {
                0, 64, 80, 96, 112, 128, 144, 160,
            };
            static const UINT sizes[8] = {
                64, 16, 16, 16, 16, 16, 16, 16,
            };
            for (UINT i = 0; i < 8; ++i)
            {
                ID3D12ShaderReflectionVariable* variable =
                    buffer->GetVariableByName(names[i]);
                if (variable == nullptr)
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                D3D12_SHADER_VARIABLE_DESC variableDesc{};
                if (FAILED(variable->GetDesc(&variableDesc)) ||
                    variableDesc.StartOffset != offsets[i] ||
                    variableDesc.Size != sizes[i])
                {
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                }
            }
        }
        else
        {
            ID3D12ShaderReflectionVariable* variable =
                buffer->GetVariableByName("fogColor");
            if (variable == nullptr)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            D3D12_SHADER_VARIABLE_DESC variableDesc{};
            if (FAILED(variable->GetDesc(&variableDesc)) ||
                variableDesc.StartOffset != 144u ||
                variableDesc.Size != 16u)
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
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
        if (FAILED(hr) || ((shader.Version >> 16) & 0xFFFFu) != 1u ||
            ((shader.Version >> 4) & 0xFu) != 5u ||
            (shader.Version & 0xFu) != 0u ||
            shader.ConstantBuffers != 1u || shader.BoundResources != 1u)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        D3D12_SHADER_INPUT_BIND_DESC bind{};
        hr = reflection->GetResourceBindingDesc(0, &bind);
        if (FAILED(hr) || bind.Type != D3D_SIT_CBUFFER ||
            bind.BindPoint != 0u || bind.BindCount != 1u ||
            bind.Space != 0u || bind.Name == nullptr ||
            std::strcmp(bind.Name, "ForwardConstants") != 0)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        hr = checkForwardBuffer(reflection.Get(), true);
        if (FAILED(hr))
            return hr;
        if (!hasSemantic(reflection.Get(), true, "POSITION", 0) ||
            !hasSemantic(reflection.Get(), true, "NORMAL", 0) ||
            !hasSemantic(reflection.Get(), true, "TANGENT", 0) ||
            !hasSemantic(reflection.Get(), true, "BINORMAL", 0) ||
            !hasSemantic(reflection.Get(), true, "COLOR", 0) ||
            !hasSemantic(reflection.Get(), true, "TEXCOORD", 0) ||
            !hasSemantic(reflection.Get(), false, "SV_Position", 0))
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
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
        if (FAILED(hr) || ((shader.Version >> 16) & 0xFFFFu) != 0u ||
            ((shader.Version >> 4) & 0xFu) != 5u ||
            (shader.Version & 0xFu) != 0u ||
            shader.ConstantBuffers != 1u || shader.BoundResources != 3u ||
            !singleTarget0(reflection.Get()))
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        bool cbuffer = false;
        bool texture = false;
        bool sampler = false;
        for (UINT i = 0; i < shader.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = reflection->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr) || bind.BindCount != 1u || bind.Space != 0u)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 0u &&
                bind.Name != nullptr &&
                std::strcmp(bind.Name, "ForwardConstants") == 0)
            {
                cbuffer = true;
            }
            else if (bind.Type == D3D_SIT_TEXTURE &&
                bind.BindPoint == 0u &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
            {
                texture = true;
            }
            else if (bind.Type == D3D_SIT_SAMPLER &&
                bind.BindPoint == 0u &&
                bind.Dimension == D3D_SRV_DIMENSION_UNKNOWN)
            {
                sampler = true;
            }
            else
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        if (!cbuffer || !texture || !sampler)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        hr = checkForwardBuffer(reflection.Get(), false);
        if (FAILED(hr))
            return hr;
        if (!hasSemantic(reflection.Get(), true, "TEXCOORD", 0) ||
            !hasSemantic(reflection.Get(), true, "COLOR", 0) ||
            !hasSemantic(reflection.Get(), true, "TEXCOORD", 1))
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        return S_OK;
    }

    HRESULT createRoot(ID3D12Device* device)
    {
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.RegisterSpace = 0;
        params[0].Constants.Num32BitValues = kRootWords;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 1;
        srvRange.BaseShaderRegister = 0;
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = 0;
        params[1].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_DESCRIPTOR_RANGE samplerRange{};
        samplerRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        samplerRange.NumDescriptors = 1;
        samplerRange.BaseShaderRegister = 0;
        samplerRange.RegisterSpace = 0;
        samplerRange.OffsetInDescriptorsFromTableStart = 0;
        params[2].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable.NumDescriptorRanges = 1;
        params[2].DescriptorTable.pDescriptorRanges = &samplerRange;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 3;
        desc.pParameters = params;
        desc.NumStaticSamplers = 0;
        desc.pStaticSamplers = nullptr;
        desc.Flags =
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3D12SerializeRootSignature(&desc,
            D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
        if (FAILED(hr) || !blob || blob->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
            blob->GetBufferSize(), IID_PPV_ARGS(&root_));
        return FAILED(hr) || !root_
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    HRESULT createPso(ID3D12Device* device, ID3DBlob* vs,
        ID3DBlob* ps)
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, 28,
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
        desc.BlendState.AlphaToCoverageEnable = FALSE;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (int i = 0; i < 8; ++i)
        {
            desc.BlendState.RenderTarget[i].BlendEnable = FALSE;
            desc.BlendState.RenderTarget[i].LogicOpEnable = FALSE;
            desc.BlendState.RenderTarget[i].SrcBlend = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlend = D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOp =
                D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].SrcBlendAlpha =
                D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlendAlpha =
                D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOpAlpha =
                D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].LogicOp =
                D3D12_LOGIC_OP_NOOP;
            desc.BlendState.RenderTarget[i].RenderTargetWriteMask =
                D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        D3D12_RENDER_TARGET_BLEND_DESC& blend =
            desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.LogicOpEnable = FALSE;
        blend.LogicOp = D3D12_LOGIC_OP_NOOP;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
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
        desc.DepthStencilState.StencilReadMask =
            D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask =
            D3D12_DEFAULT_STENCIL_WRITE_MASK;
        desc.DepthStencilState.FrontFace.StencilFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilDepthFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilPassOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilFunc =
            D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.BackFace.StencilFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilDepthFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilPassOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilFunc =
            D3D12_COMPARISON_FUNC_ALWAYS;
        desc.IBStripCutValue =
            D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        const HRESULT hr = device->CreateGraphicsPipelineState(
            &desc, IID_PPV_ARGS(&pso_));
        return FAILED(hr) || !pso_
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    ID3D12Device* device_ = nullptr;
    bool ready_ = false;
};

} // namespace r5::native
