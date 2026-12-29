#pragma once
// N6 M1 C: R4 D3D11 rigid-body diagnostic pass, mirroring the native A pass
// on the isolated deferred diagnostic context. Consumes only the frozen
// shared API (ogsr_engine/Include/level_rigid.h by B, level_rigid_shader.h by
// A, both authored concurrently): level_rigid::source / level_rigid::
// Constants (208 bytes, b0 row_major) and the std-only level_rigid::Stream /
// validate / receipt functions. The pass runs after all static geometry and
// before readbacks and output, reusing the already-bound MRT pair (R32_UINT
// id, RGBA8 colour, D32_FLOAT depth LESS write), viewport and scissor with
// solid no-cull, with its own immutable VB/IB per draw and a per-draw b0, in
// the actual issued order (dense 0-based ordinal, id = 0x80000000u|ordinal).
// An inactive stream costs zero GPU work. Immutable buffers stay alive until
// the command list has executed; every failure poisons (fails closed) and no
// state leaks out of the deferred context.

#include <climits>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <wrl/client.h>

#include "../../Include/level_rigid.h"
#include "../../Include/level_rigid_shader.h"
#include "../../Include/r5_shader.h"

namespace r4diag {
namespace rigid {

using Microsoft::WRL::ComPtr;

static_assert(sizeof(level_rigid::Vertex) == 24u, "level_rigid::Vertex must be 24 bytes");
static_assert(sizeof(level_rigid::Constants) == 208u, "level_rigid::Constants must be 208 bytes");
static_assert(sizeof(level_rigid::Constants) % 16u == 0u, "level_rigid::Constants must be a D3D11 constant buffer");

struct Pipeline {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> inputLayout;
    ComPtr<ID3D11Buffer> constantBuffer; // dynamic 208-byte b0, rewritten per draw
};

inline bool checkConstantsVar(
    ID3D11ShaderReflectionConstantBuffer* cb,
    const char* name,
    UINT expectedOffset,
    UINT expectedSize) {
    ID3D11ShaderReflectionVariable* var = cb->GetVariableByName(name);
    if (!var) {
        Msg("LEVELDRAW error r4rigid_reflect_missing_var_%s", name);
        return false;
    }
    D3D11_SHADER_VARIABLE_DESC desc{};
    const HRESULT hr = var->GetDesc(&desc);
    if (FAILED(hr) || desc.StartOffset != expectedOffset || desc.Size != expectedSize) {
        Msg("LEVELDRAW error r4rigid_reflect_var_mismatch_%s", name);
        return false;
    }
    return true;
}

// The shared frozen cbuffer sits at bind point b0 with the exact 208-byte
// layout: vp@0/64, world@64/64, previous@128/64, id@192/4, pad@196/12.
inline bool validateConstants(ID3D11ShaderReflection* refl, const char* stage) {
    D3D11_SHADER_INPUT_BIND_DESC bindDesc{};
    bool found = false;
    for (UINT i = 0u;; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC d{};
        HRESULT hr = refl->GetResourceBindingDesc(i, &d);
        if (FAILED(hr))
            break;
        if (d.Type == D3D_SIT_CBUFFER && d.BindPoint == 0u) {
            bindDesc = d;
            found = true;
            break;
        }
    }
    if (!found || bindDesc.Type != D3D_SIT_CBUFFER || bindDesc.BindCount != 1u) {
        Msg("LEVELDRAW error r4rigid_reflect_cbuffer_binding_mismatch_%s", stage);
        return false;
    }

    ID3D11ShaderReflectionConstantBuffer* cb = refl->GetConstantBufferByName(bindDesc.Name);
    if (!cb) {
        Msg("LEVELDRAW error r4rigid_reflect_missing_cbuffer_%s", stage);
        return false;
    }
    D3D11_SHADER_BUFFER_DESC cbDesc{};
    HRESULT hr = cb->GetDesc(&cbDesc);
    if (FAILED(hr) || cbDesc.Size != sizeof(level_rigid::Constants)) {
        Msg("LEVELDRAW error r4rigid_reflect_cbuffer_size_mismatch_%s", stage);
        return false;
    }

    return checkConstantsVar(cb, "vp", 0u, 64u) &&
        checkConstantsVar(cb, "world", 64u, 64u) &&
        checkConstantsVar(cb, "previous", 128u, 64u) &&
        checkConstantsVar(cb, "id", 192u, 4u) &&
        checkConstantsVar(cb, "pad", 196u, 12u);
}

// D3DReflect of the frozen shared source: VSMain takes exactly POSITION0 and
// NORMAL0 (float3, registers 0/1, mask xyz) and binds the b0 cbuffer;
// PSMain writes exactly SV_Target0 (uint, mask x) and SV_Target1 (float4).
inline bool validateReflection(ID3DBlob* vsBlob, ID3DBlob* psBlob) {
    ComPtr<ID3D11ShaderReflection> vsRefl;
    HRESULT hr = D3DReflect(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), IID_PPV_ARGS(&vsRefl));
    if (FAILED(hr) || !vsRefl) {
        Msg("LEVELDRAW error r4rigid_vs_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    if (!validateConstants(vsRefl.Get(), "vs"))
        return false;

    D3D11_SHADER_DESC vsDesc{};
    hr = vsRefl->GetDesc(&vsDesc);
    if (FAILED(hr) || vsDesc.InputParameters != 2u) {
        Msg("LEVELDRAW error r4rigid_reflect_vs_inputs");
        return false;
    }
    static const char* const names[2] = { "POSITION", "NORMAL" };
    for (UINT i = 0u; i < 2u; ++i) {
        D3D11_SIGNATURE_PARAMETER_DESC inDesc{};
        hr = vsRefl->GetInputParameterDesc(i, &inDesc);
        if (FAILED(hr) || !inDesc.SemanticName ||
            std::strcmp(inDesc.SemanticName, names[i]) != 0 || inDesc.SemanticIndex != 0u ||
            inDesc.Register != i || inDesc.Mask != 0x7u ||
            inDesc.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32) {
            Msg("LEVELDRAW error r4rigid_reflect_vs_semantic_%s", names[i]);
            return false;
        }
    }

    ComPtr<ID3D11ShaderReflection> psRefl;
    hr = D3DReflect(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), IID_PPV_ARGS(&psRefl));
    if (FAILED(hr) || !psRefl) {
        Msg("LEVELDRAW error r4rigid_ps_reflect_failed_0x%08x", static_cast<unsigned>(hr));
        return false;
    }
    if (!validateConstants(psRefl.Get(), "ps"))
        return false;
    D3D11_SHADER_DESC psDesc{};
    hr = psRefl->GetDesc(&psDesc);
    if (FAILED(hr) || psDesc.OutputParameters != 2u) {
        Msg("LEVELDRAW error r4rigid_reflect_ps_outputs");
        return false;
    }
    D3D11_SIGNATURE_PARAMETER_DESC outDesc0{};
    hr = psRefl->GetOutputParameterDesc(0u, &outDesc0);
    if (FAILED(hr) || !outDesc0.SemanticName ||
        std::strcmp(outDesc0.SemanticName, "SV_Target") != 0 || outDesc0.SemanticIndex != 0u ||
        outDesc0.SystemValueType != D3D_NAME_TARGET ||
        outDesc0.ComponentType != D3D_REGISTER_COMPONENT_UINT32 || outDesc0.Mask != 0x1u) {
        Msg("LEVELDRAW error r4rigid_reflect_ps_target0_type");
        return false;
    }
    D3D11_SIGNATURE_PARAMETER_DESC outDesc1{};
    hr = psRefl->GetOutputParameterDesc(1u, &outDesc1);
    if (FAILED(hr) || !outDesc1.SemanticName ||
        std::strcmp(outDesc1.SemanticName, "SV_Target") != 0 || outDesc1.SemanticIndex != 1u ||
        outDesc1.SystemValueType != D3D_NAME_TARGET ||
        outDesc1.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32 || outDesc1.Mask != 0xFu) {
        Msg("LEVELDRAW error r4rigid_reflect_ps_target1_type");
        return false;
    }
    return true;
}

inline bool createPipeline(ID3D11Device* device, Pipeline& out) {
    constexpr UINT compileFlags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    const size_t sourceLen = sizeof(level_rigid::source) - 1u;

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> errBlob;

    HRESULT hr = r5_shader::compile(
        level_rigid::source, sourceLen, "level_rigid_shader.h",
        nullptr, nullptr, "VSMain", "vs_5_0", compileFlags, 0u, &vsBlob, &errBlob);
    if (FAILED(hr) || !vsBlob) {
        Msg("LEVELDRAW error r4rigid_compile_vs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    errBlob.Reset();
    hr = r5_shader::compile(
        level_rigid::source, sourceLen, "level_rigid_shader.h",
        nullptr, nullptr, "PSMain", "ps_5_0", compileFlags, 0u, &psBlob, &errBlob);
    if (FAILED(hr) || !psBlob) {
        Msg("LEVELDRAW error r4rigid_compile_ps_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    if (!validateReflection(vsBlob.Get(), psBlob.Get())) {
        return false;
    }

    hr = device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &out.vs);
    if (FAILED(hr) || !out.vs) {
        Msg("LEVELDRAW error r4rigid_create_vs_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    hr = device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &out.ps);
    if (FAILED(hr) || !out.ps) {
        Msg("LEVELDRAW error r4rigid_create_ps_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    // POSITION0 float3 at offset 0, NORMAL0 float3 at offset 12, 24-byte
    // stride: exactly level_rigid::Vertex.
    static const D3D11_INPUT_ELEMENT_DESC inputElem[2] = {
        { "POSITION", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, 0u, D3D11_INPUT_PER_VERTEX_DATA, 0u },
        { "NORMAL", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, 12u, D3D11_INPUT_PER_VERTEX_DATA, 0u }
    };
    hr = device->CreateInputLayout(
        inputElem, 2u, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &out.inputLayout);
    if (FAILED(hr) || !out.inputLayout) {
        Msg("LEVELDRAW error r4rigid_create_input_layout_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(level_rigid::Constants);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = device->CreateBuffer(&cbDesc, nullptr, &out.constantBuffer);
    if (FAILED(hr) || !out.constantBuffer) {
        Msg("LEVELDRAW error r4rigid_create_cb_0x%08x", static_cast<unsigned>(hr));
        return false;
    }

    return true;
}

// Issues the validated stream on the deferred context in the actual issued
// order. Every draw gets its own immutable VB/IB (whole local VB+IB, copied
// by CreateBuffer) and its own b0 upload; the buffers are appended to
// keepAlive and must outlive ExecuteCommandList. The draws actually issued
// are appended to issuedOut in order for the receipt.
inline bool issue(
    ID3D11Device* device,
    ID3D11DeviceContext* deferred,
    const level_rigid::Stream& stream,
    const float* viewProjection,
    const Pipeline& pipe,
    ID3D11RasterizerState* rasterizer,
    ID3D11DepthStencilState* depthStencil,
    ID3D11BlendState* blend,
    std::vector<ComPtr<ID3D11Buffer>>& keepAlive,
    level_rigid::Stream& issuedOut) {
    if (!stream.active || !level_rigid::validate(stream)) {
        Msg("LEVELDRAW error r4rigid_validate");
        return false;
    }

    issuedOut = level_rigid::Stream{};
    issuedOut.active = true;
    issuedOut.generation = stream.generation;
    issuedOut.draws.reserve(stream.draws.size());

    // Same state family as the static pass: solid no-cull with scissor (the
    // viewport/scissor/RTVs/DSV stay bound from it), depth LESS write, no
    // blending; only the shader pair, IA layout and b0 change per pass.
    deferred->IASetInputLayout(pipe.inputLayout.Get());
    deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    deferred->VSSetShader(pipe.vs.Get(), nullptr, 0u);
    deferred->PSSetShader(pipe.ps.Get(), nullptr, 0u);
    ID3D11Buffer* cbPtr = pipe.constantBuffer.Get();
    deferred->VSSetConstantBuffers(0u, 1u, &cbPtr);
    deferred->PSSetConstantBuffers(0u, 1u, &cbPtr);
    deferred->RSSetState(rasterizer);
    deferred->OMSetDepthStencilState(depthStencil, 0u);
    deferred->OMSetBlendState(blend, nullptr, 0xFFFFFFFFu);

    uint32_t ordinal = 0u;
    for (const level_rigid::Draw& d : stream.draws) {
        // Guard all sizes and the allocation before any CreateBuffer.
        if (d.vb.size() > static_cast<size_t>(UINT32_MAX) / sizeof(level_rigid::Vertex) ||
            d.ib.size() > static_cast<size_t>(UINT32_MAX) / sizeof(uint16_t) ||
            d.count == 0u || (d.count % 3u) != 0u ||
            static_cast<uint64_t>(d.first) + static_cast<uint64_t>(d.count) > static_cast<uint64_t>(d.ib.size())) {
            Msg("LEVELDRAW error r4rigid_draw_guard_%u", ordinal);
            return false;
        }
        const UINT vbBytes = static_cast<UINT>(d.vb.size() * sizeof(level_rigid::Vertex));
        const UINT ibBytes = static_cast<UINT>(d.ib.size() * sizeof(uint16_t));

        D3D11_BUFFER_DESC vbDesc{};
        vbDesc.ByteWidth = vbBytes;
        vbDesc.Usage = D3D11_USAGE_IMMUTABLE;
        vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA vbData{};
        vbData.pSysMem = d.vb.data();
        ComPtr<ID3D11Buffer> vb;
        HRESULT hr = device->CreateBuffer(&vbDesc, &vbData, &vb);
        if (FAILED(hr) || !vb) {
            Msg("LEVELDRAW error r4rigid_create_vb_%u_0x%08x", ordinal, static_cast<unsigned>(hr));
            return false;
        }

        D3D11_BUFFER_DESC ibDesc{};
        ibDesc.ByteWidth = ibBytes;
        ibDesc.Usage = D3D11_USAGE_IMMUTABLE;
        ibDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
        D3D11_SUBRESOURCE_DATA ibData{};
        ibData.pSysMem = d.ib.data();
        ComPtr<ID3D11Buffer> ib;
        hr = device->CreateBuffer(&ibDesc, &ibData, &ib);
        if (FAILED(hr) || !ib) {
            Msg("LEVELDRAW error r4rigid_create_ib_%u_0x%08x", ordinal, static_cast<unsigned>(hr));
            return false;
        }

        // Immutable buffers stay alive until the command list has executed.
        keepAlive.push_back(vb);
        keepAlive.push_back(ib);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        hr = deferred->Map(cbPtr, 0u, D3D11_MAP_WRITE_DISCARD, 0u, &mapped);
        if (FAILED(hr) || !mapped.pData) {
            Msg("LEVELDRAW error r4rigid_map_cb_%u_0x%08x", ordinal, static_cast<unsigned>(hr));
            return false;
        }
        auto* constants = static_cast<level_rigid::Constants*>(mapped.pData);
        std::memcpy(constants->vp, viewProjection, sizeof(constants->vp));
        std::memcpy(constants->world, d.world, sizeof(constants->world));
        std::memcpy(constants->previous, d.previous, sizeof(constants->previous));
        constants->id = 0x80000000u | ordinal; // MRT id: dense 0-based ordinal
        constants->pad[0] = 0u;
        constants->pad[1] = 0u;
        constants->pad[2] = 0u;
        deferred->Unmap(cbPtr, 0u);

        const UINT stride = sizeof(level_rigid::Vertex);
        const UINT offset = 0u;
        ID3D11Buffer* vbPtr = vb.Get();
        deferred->IASetVertexBuffers(0u, 1u, &vbPtr, &stride, &offset);
        deferred->IASetIndexBuffer(ib.Get(), DXGI_FORMAT_R16_UINT, 0u);
        deferred->DrawIndexed(d.count, d.first, 0);

        issuedOut.draws.push_back(d);
        ++ordinal;
    }

    return true;
}

// <view>.rigid raw receipt: little-endian words without header, exactly the
// frozen 46 words per issued draw. Checked against overflow before any
// reserve or append; an empty active stream yields zero bytes.
inline bool receiptBytes(const level_rigid::Stream& issued, std::string& outBytes) {
    const std::vector<uint32_t> words = level_rigid::receipt(issued);
    if (words.size() > static_cast<size_t>(SIZE_MAX) / 4u) {
        return false;
    }
    outBytes.clear();
    outBytes.reserve(words.size() * 4u);
    for (uint32_t w : words) {
        for (unsigned shift = 0u; shift < 32u; shift += 8u)
            outBytes.push_back(static_cast<char>((w >> shift) & 0xFFu));
    }
    return true;
}

} // namespace rigid
} // namespace r4diag
