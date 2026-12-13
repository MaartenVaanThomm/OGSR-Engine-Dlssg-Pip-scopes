#pragma once

// r5_native_rigid.h — N6 M1 (A): native D3D12 side of the rigid-body
// diagnostic overlay.
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL, the C++ standard library, the shared
// level_rigid_shader.h constants and the sibling arena/pipeline units.
// C++20, NOMINMAX, namespace r5::native. Single render thread; no
// exceptions escape.
//
// The producer's stream type is level_rigid::Stream (frozen N6 M1
// interface, owned by level_rigid.h): active, generation, draws[] with
// object, lifetime, model, child, bone, mesh, first, count, vertices,
// history, world[16], previous[16], vb[] of 24-byte position+normal
// vertices and ib[] of uint16 indices. Compile-time size checks below
// pin the vertex and matrix ABI the input layout relies on.
//
// Placement: the caller issues record() after all its static geometry
// with the same viewport, scissor and MRT bindings still set. record()
// sets its own root signature and PSO, so after a frame that drew at
// least one rigid draw the caller must restore its own root signature
// and PSO. Inactive streams cost no GPU work at all: no pipeline
// compile, no uploads, no state changes.
//
// Per issued draw (GPU issue order, dense 0-based cursor): the whole
// local VB (vertices * 24 bytes) and IB (indices * 2 bytes) are uploaded
// through the slot-owned frame arena, one b0 constant buffer carrying
// the view projection, the draw world/previous matrices and the MRT id
// (0x80000000u | cursor) is bound by GPU virtual address — no
// descriptors — and the draw is issued indexed with (count, first,
// base 0). Every successfully issued draw appends one IssuedDraw to the
// caller's vector in issue order; receipt() serializes that vector to
// the 46-word-per-draw raw LE file body at retire time.
//
// Failure model: bad pointers report E_POINTER, malformed stream data
// reports E_INVALIDARG, exhausted arena or host allocation reports
// E_OUTOFMEMORY. Shader compile and PSO creation failures propagate.
// Failed calls append nothing further and leave the generation out
// parameter zeroed; the caller poisons its sticky HRESULT.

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
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../../Include/level_rigid.h"
#include "../../Include/level_rigid_shader.h"
#include "r5_native_arena.h"
#include "r5_native_pipeline.h"

namespace r5::native
{

class RigidPass
{
public:
    static constexpr std::uint32_t kIdHighBit = 0x80000000u;
    static constexpr std::size_t kMaxDraws = 4096;
    static constexpr std::size_t kMaxVertices = 65536;
    static constexpr std::size_t kVertexBytes = 24;
    static constexpr std::size_t kReceiptWordsPerDraw = 46;

    // One actually issued draw, in GPU issue order. Plain data: the
    // retire path serializes these with no further GPU or stream access.
    struct IssuedDraw
    {
        std::uint32_t object = 0;
        std::uint32_t lifetime = 0;
        std::uint64_t model = 0;
        std::uint32_t child = 0;
        std::uint32_t bone = 0;
        std::uint64_t mesh = 0;
        std::uint32_t first = 0;
        std::uint32_t count = 0;
        std::uint32_t vertices = 0;
        bool history = false;
        float world[16]{};
        float previous[16]{};
    };

    RigidPass() = default;
    RigidPass(const RigidPass&) = delete;
    RigidPass& operator=(const RigidPass&) = delete;

    static_assert(sizeof(level_rigid::Vertex) == kVertexBytes,
        "level_rigid::Vertex must be 24 bytes (position + normal)");
    static_assert(sizeof(level_rigid::Draw::world) == 16 * sizeof(float),
        "level_rigid::Draw::world must be 16 floats");
    static_assert(sizeof(level_rigid::Draw::previous) == 16 * sizeof(float),
        "level_rigid::Draw::previous must be 16 floats");

    // Issues every draw of an active stream in order. Clears issued and
    // zeroes generation first; on success generation carries the stream
    // generation and drew reports whether any draw was issued (false for
    // empty streams, which still carry the generation). Inactive streams
    // return S_OK immediately with empty output: zero GPU cost.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const float viewProjection[16],
        const level_rigid::Stream& stream, std::vector<IssuedDraw>& issued,
        std::uint32_t& generation, bool& drew)
    {
        issued.clear();
        generation = 0;
        drew = false;
        if (!stream.active)
            return S_OK;
        if (device == nullptr || list == nullptr || arena == nullptr ||
            viewProjection == nullptr)
        {
            return E_POINTER;
        }
        if (stream.generation == 0)
            return E_INVALIDARG;
        if (stream.draws.size() > kMaxDraws)
            return E_INVALIDARG;
        if (stream.draws.empty())
        {
            generation = stream.generation;
            return S_OK;
        }
        HRESULT hr = ensure(device);
        if (FAILED(hr))
            return hr;
        try
        {
            issued.reserve(stream.draws.size());
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        list->SetGraphicsRootSignature(cache_->root());
        list->SetPipelineState(pso_);
        std::uint32_t cursor = 0;
        for (const auto& draw : stream.draws)
        {
            hr = drawOnce(list, arena, viewProjection, draw, cursor, issued);
            if (FAILED(hr))
                return hr;
            ++cursor;
        }
        drew = !issued.empty();
        generation = stream.generation;
        return S_OK;
    }

    // Serializes issued draws (GPU issue order) to the raw LE file body:
    // 46 words per draw — ordinal, object, lifetime, modelLo/Hi, child,
    // bone, meshLo/Hi, first, count, vertices, history, generation, then
    // world[16] and previous[16] float bits. Empty input yields empty
    // output. Throws std::length_error on oversized input, may throw
    // std::bad_alloc; the caller converts to HRESULT.
    static std::string receipt(
        const std::vector<IssuedDraw>& draws, std::uint32_t generation)
    {
        if (draws.size() > kMaxDraws)
            throw std::length_error("rigid receipt too large");
        if (draws.size() >
            (std::numeric_limits<std::size_t>::max() / kReceiptWordsPerDraw) /
                sizeof(std::uint32_t))
        {
            throw std::length_error("rigid receipt too large");
        }
        std::string bytes;
        bytes.reserve(draws.size() * kReceiptWordsPerDraw * sizeof(std::uint32_t));
        std::uint32_t ordinal = 0;
        for (const IssuedDraw& draw : draws)
        {
            appendLe32(bytes, ordinal++);
            appendLe32(bytes, draw.object);
            appendLe32(bytes, draw.lifetime);
            appendLe64(bytes, draw.model);
            appendLe32(bytes, draw.child);
            appendLe32(bytes, draw.bone);
            appendLe64(bytes, draw.mesh);
            appendLe32(bytes, draw.first);
            appendLe32(bytes, draw.count);
            appendLe32(bytes, draw.vertices);
            appendLe32(bytes, draw.history ? 1u : 0u);
            appendLe32(bytes, generation);
            for (float value : draw.world)
                appendBits(bytes, value);
            for (float value : draw.previous)
                appendBits(bytes, value);
        }
        return bytes;
    }

    void reset()
    {
        cache_.reset();
        pso_ = nullptr;
        vs_.Reset();
        ps_.Reset();
    }

private:
    HRESULT drawOnce(ID3D12GraphicsCommandList* list, FrameArena* arena,
        const float viewProjection[16], const level_rigid::Draw& draw,
        std::uint32_t cursor, std::vector<IssuedDraw>& issued)
    {
        if (cursor >= kMaxDraws)
            return E_INVALIDARG;
        const std::size_t vbCount = draw.vb.size();
        const std::size_t ibCount = draw.ib.size();
        const std::uint32_t count = draw.count;
        const std::uint32_t first = draw.first;
        const std::uint32_t vertices = draw.vertices;
        if (count == 0 || count % 3 != 0)
            return E_INVALIDARG;
        if (vbCount == 0 || vbCount > kMaxVertices)
            return E_INVALIDARG;
        if (ibCount == 0 ||
            ibCount > static_cast<std::size_t>((std::numeric_limits<UINT>::max)()) / 2)
            return E_INVALIDARG;
        const std::uint64_t indexEnd =
            static_cast<std::uint64_t>(first) + count;
        if (indexEnd > ibCount)
            return E_INVALIDARG;
        if (vertices == 0 || vertices > vbCount)
            return E_INVALIDARG;
        const std::uint64_t vbBytes =
            static_cast<std::uint64_t>(vbCount) * kVertexBytes;
        const std::uint64_t ibBytes =
            static_cast<std::uint64_t>(ibCount) * sizeof(std::uint16_t);
        if (vbBytes > (std::numeric_limits<UINT>::max)() ||
            ibBytes > (std::numeric_limits<UINT>::max)())
        {
            return E_INVALIDARG;
        }

        level_rigid::Constants constants{};
        std::memcpy(constants.vp, viewProjection, sizeof constants.vp);
        std::memcpy(constants.world, draw.world, sizeof constants.world);
        std::memcpy(constants.previous, draw.previous, sizeof constants.previous);
        constants.id = kIdHighBit | cursor;
        UploadSlice constantsUpload{};
        HRESULT hr = arena->constants(&constants, sizeof constants, constantsUpload);
        if (FAILED(hr))
            return hr;
        UploadSlice vertexUpload{};
        hr = arena->upload(vbBytes, 16, vertexUpload);
        if (FAILED(hr))
            return hr;
        std::memcpy(vertexUpload.cpu, draw.vb.data(),
            static_cast<std::size_t>(vbBytes));
        UploadSlice indexUpload{};
        hr = arena->upload(ibBytes, 16, indexUpload);
        if (FAILED(hr))
            return hr;
        std::memcpy(indexUpload.cpu, draw.ib.data(),
            static_cast<std::size_t>(ibBytes));

        list->SetGraphicsRootConstantBufferView(0, constantsUpload.gpu);
        D3D12_VERTEX_BUFFER_VIEW vbView{};
        vbView.BufferLocation = vertexUpload.gpu;
        vbView.SizeInBytes = static_cast<UINT>(vbBytes);
        vbView.StrideInBytes = static_cast<UINT>(kVertexBytes);
        list->IASetVertexBuffers(0, 1, &vbView);
        D3D12_INDEX_BUFFER_VIEW ibView{};
        ibView.BufferLocation = indexUpload.gpu;
        ibView.SizeInBytes = static_cast<UINT>(ibBytes);
        ibView.Format = DXGI_FORMAT_R16_UINT;
        list->IASetIndexBuffer(&ibView);
        list->DrawIndexedInstanced(count, 1, first, 0, 0);

        IssuedDraw record{};
        record.object = draw.object;
        record.lifetime = draw.lifetime;
        record.model = draw.model;
        record.child = draw.child;
        record.bone = draw.bone;
        record.mesh = draw.mesh;
        record.first = first;
        record.count = count;
        record.vertices = vertices;
        record.history = draw.history ? true : false;
        std::memcpy(record.world, draw.world, sizeof record.world);
        std::memcpy(record.previous, draw.previous, sizeof record.previous);
        try
        {
            issued.push_back(record);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        return S_OK;
    }

    HRESULT ensure(ID3D12Device* device)
    {
        if (cache_)
            return S_OK;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3DCompile(level_rigid::source, sizeof(level_rigid::source) - 1,
            "level_rigid_shader.h", nullptr, nullptr, "VSMain", "vs_5_0",
            flags, 0, &vs_, &errors);
        if (FAILED(hr) || !vs_ || vs_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = D3DCompile(level_rigid::source, sizeof(level_rigid::source) - 1,
            "level_rigid_shader.h", nullptr, nullptr, "PSMain", "ps_5_0",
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
        const std::vector<ShaderBinding> cbuffer = {
            { "LevelRigidConstants", D3D_SIT_CBUFFER, 0, 1, 0,
                static_cast<UINT>(sizeof(level_rigid::Constants)) },
        };
        hr = cache_->get(desc, cbuffer, cbuffer, &pso_);
        return FAILED(hr) ? hr : (pso_ ? S_OK : E_FAIL);
    }

    // Same MRT/depth/rasterizer contract as the static diagnostic pass,
    // plus the NORMAL0 input: id R32_UINT, color RGBA8, D32_FLOAT depth
    // LESS-write, one viewport/scissor, solid fill, no culling.
    void fillPipelineDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) const
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        desc.pRootSignature = cache_->root();
        desc.VS.pShaderBytecode = vs_->GetBufferPointer();
        desc.VS.BytecodeLength = vs_->GetBufferSize();
        desc.PS.pShaderBytecode = ps_->GetBufferPointer();
        desc.PS.BytecodeLength = ps_->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements = 2;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (auto& target : desc.BlendState.RenderTarget)
        {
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
    }

    static void appendLe32(std::string& bytes, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<char>((value >> shift) & 0xffu));
    }

    static void appendLe64(std::string& bytes, std::uint64_t value)
    {
        appendLe32(bytes, static_cast<std::uint32_t>(value & 0xffffffffull));
        appendLe32(bytes, static_cast<std::uint32_t>((value >> 32) & 0xffffffffull));
    }

    static void appendBits(std::string& bytes, float value)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        appendLe32(bytes, bits);
    }

    std::unique_ptr<PipelineCache> cache_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    ID3D12PipelineState* pso_ = nullptr;
};

} // namespace r5::native
