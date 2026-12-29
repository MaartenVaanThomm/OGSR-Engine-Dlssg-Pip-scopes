#include "mini_test.h"

#include "../ogsr_engine/Include/level_scope_depth.h"
#include "../ogsr_engine/Include/level_scope_depth_shader.h"

#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

namespace
{
std::array<level_reticle::Vertex, 3> inputTriangle()
{
    std::array<level_reticle::Vertex, 3> input{};
    input[0].hpos = {-1.f, -1.f, 0.6f, 1.f};
    input[1].hpos = {2.f, -1.f, 0.8f, 2.f};
    input[2].hpos = {-1.f, 2.f, 1.f, 3.f};
    input[0].tc0 = {0.f, 0.f};
    input[1].tc0 = {1.f, 0.f};
    input[2].tc0 = {0.f, 1.f};
    return input;
}

TEST(LevelScopeDepth, RimScaleAndEyecupFit)
{
    level_reticle::Params params{};
    params.pipParams.w = 1.04f;
    CHECK_NEAR(level_scope_depth::holeScale(params), 1.04f * 1.01f * (0.5f / 0.48f), 1e-6f);
    params.pipParams.w = 2.f;
    CHECK_NEAR(level_scope_depth::holeScale(params), 2.f * 1.02f * (0.5f / 0.48f), 1e-6f);
    params.eyecupCW = 1.001f;
    params.eyecupFitZ = 0.9f;
    CHECK_NEAR(level_scope_depth::holeScale(params), 2.f * 1.02f * (0.5f / 0.48f), 1e-6f);
    params.eyecupCW = 2.f;
    CHECK_NEAR(level_scope_depth::holeScale(params), 2.f * 0.9f * (0.5f / 0.48f), 1e-6f);
}

TEST(LevelScopeDepth, UsesPreGeometryShaderMeshAndDiscardsMarkedTriangles)
{
    const auto input = inputTriangle();
    level_reticle::Draw generic{};
    generic.psVariant = level_reticle::PsVariant::Generic;
    generic.params.pipParams = {1.f, 2.f, 0.f, 2.f};
    generic.inputVertices.assign(input.begin(), input.end());
    generic.inputVertices.insert(generic.inputVertices.end(), input.begin(), input.end());
    generic.inputVertices.back().tc0.x = 1.5001f;
    generic.vertices.resize(3); // Poisoned post-GS coordinates.
    auto other = generic;
    other.psVariant = level_reticle::PsVariant::Pso;
    level_reticle::Stream stream{};
    stream.active = true;
    stream.draws = {generic, other};

    std::vector<level_scope_depth::Vertex> vertices;
    CHECK(level_scope_depth::buildVertices(stream, vertices));
    CHECK_EQ(vertices.size(), 3u);
    if (vertices.size() != 3)
        return;
    const float s = 2.f * 1.02f * (0.5f / 0.48f);
    // UV (.5,.5) sits halfway between vertices 1 and 2, at clip w=2.5.
    CHECK_NEAR(vertices[0].clip.x, 0.5f - 1.5f * s, 1e-6f);
    CHECK_NEAR(vertices[0].clip.y, 0.5f - 1.5f * s, 1e-6f);
    CHECK_NEAR(vertices[0].clip.z, (0.9f - 0.3f * s) * 0.5f, 1e-6f);
    CHECK_NEAR(vertices[0].clip.w, 2.5f - 1.5f * s, 1e-6f);
    for (std::size_t i = 0; i < vertices.size(); ++i)
    {
        CHECK_EQ(vertices[i].uv.x, input[i].tc0.x);
        CHECK_EQ(vertices[i].uv.y, input[i].tc0.y);
        CHECK_EQ(vertices[i].maskUv, 1u);
    }
}

TEST(LevelScopeDepth, UnityAndDegenerateUvKeepClipPositions)
{
    auto input = inputTriangle();
    level_reticle::Params params{};
    params.pipParams = {1.f, 2.f, 0.f, 1.001f};
    auto vertices = level_scope_depth::glassTriangle(input.data(), params);
    CHECK_EQ(vertices[0].clip.z, input[0].hpos.z);
    CHECK_EQ(vertices[0].maskUv, 0u);

    params.pipParams.w = 2.f;
    input[2].tc0 = {0.5f, 0.f};
    vertices = level_scope_depth::glassTriangle(input.data(), params);
    CHECK_EQ(vertices[2].clip.x, input[2].hpos.x);
    CHECK_EQ(vertices[2].clip.y, input[2].hpos.y);
    CHECK_EQ(vertices[2].clip.z, input[2].hpos.z);
    CHECK_EQ(vertices[2].clip.w, input[2].hpos.w);
    CHECK_EQ(vertices[2].maskUv, 1u);
}

TEST(LevelScopeDepth, ThermalSelectionRequiresNamedSightAndActiveMode)
{
    level_reticle::ShaderExports ex{};
    ex.valid = true;
    level_reticle::Draw draw{};
    draw.psVariant = level_reticle::PsVariant::Generic;
    draw.psName = "3dss_reticle";
    for (const auto* name : {"crosshair\\crosshair_pn23", "crosshair\\crosshair_gauss"})
    {
        draw.sBase.name = name;
        ex.param3.x = 1.f;
        CHECK(!level_reticle::usesThermalPixelShader(draw, ex));
        ex.param3.x = 2.f;
        CHECK(level_reticle::usesThermalPixelShader(draw, ex));
        ex.param3.x = 3.f;
        CHECK(level_reticle::usesThermalPixelShader(draw, ex));
        ex.markNumber.x = 2.f;
        CHECK(!level_reticle::usesThermalPixelShader(draw, ex));
        ex.markNumber.x = 0.f;
    }
    draw.sBase.name = "crosshair\\crosshair_susat";
    CHECK(!level_reticle::usesThermalPixelShader(draw, ex));
    draw.sBase.name = "crosshair\\crosshair_gauss";
    ex.valid = false;
    CHECK(!level_reticle::usesThermalPixelShader(draw, ex));
}

TEST(LevelScopeDepth, ThermalHousingKeepsOriginalClipOnlyWithBodyOff)
{
    auto input = inputTriangle();
    input.back().tc0.x = 1.5001f;
    level_reticle::Stream stream{};
    auto& draw = stream.draws.emplace_back();
    draw.psVariant = level_reticle::PsVariant::Generic;
    draw.params.pipParams = {0.f, 2.f, 0.f, 2.f};
    draw.inputVertices.assign(input.begin(), input.end());
    draw.vertices.resize(3);
    std::vector<level_scope_depth::Vertex> out;
    CHECK(level_scope_depth::buildVertices(stream, out));
    CHECK(out.empty());
    CHECK(level_scope_depth::buildVertices(stream, out, true));
    CHECK_EQ(out.size(), 3u);
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        CHECK_EQ(out[i].clip.z, input[i].hpos.z);
        CHECK_EQ(out[i].uv.x, input[i].tc0.x);
        CHECK_EQ(out[i].maskUv, 1u);
    }
    draw.params.pipParams.x = 1.f;
    CHECK(level_scope_depth::buildVertices(stream, out, true));
    CHECK(out.empty());
}

TEST(LevelScopeDepth, ShaderCompilesAndWritesOnlyDepth)
{
    using level_scope_depth_shader::source;
    using Microsoft::WRL::ComPtr;
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
        D3DCOMPILE_WARNINGS_ARE_ERRORS;
    const auto compile = [](const char* entry, const char* profile, ComPtr<ID3DBlob>& bytecode) {
        ComPtr<ID3DBlob> errors;
        const HRESULT hr = D3DCompile(source, sizeof(source) - 1, "level_scope_depth_shader.h",
            nullptr, nullptr, entry, profile, flags, 0, bytecode.GetAddressOf(), errors.GetAddressOf());
        if (FAILED(hr))
            mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) :
                "D3DCompile failed");
        return SUCCEEDED(hr);
    };
    ComPtr<ID3DBlob> vs, ps;
    if (!compile("VSMain", "vs_5_0", vs) || !compile("PSMain", "ps_5_0", ps))
        return;

    ComPtr<ID3D11ShaderReflection> reflection;
    const HRESULT reflected = D3DReflect(ps->GetBufferPointer(), ps->GetBufferSize(),
        IID_PPV_ARGS(reflection.GetAddressOf()));
    CHECK(SUCCEEDED(reflected));
    if (FAILED(reflected))
        return;

    D3D11_SHADER_DESC desc{};
    CHECK(SUCCEEDED(reflection->GetDesc(&desc)));
    CHECK_EQ(desc.OutputParameters, 1u);
    D3D11_SIGNATURE_PARAMETER_DESC output{};
    CHECK(SUCCEEDED(reflection->GetOutputParameterDesc(0, &output)));
    CHECK(output.SystemValueType == D3D_NAME_DEPTH);

    D3D11_SHADER_INPUT_BIND_DESC depth{};
    CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("worldDepth", &depth)));
    CHECK(depth.Type == D3D_SIT_TEXTURE);
    CHECK(depth.Dimension == D3D_SRV_DIMENSION_TEXTURE2D);
    CHECK_EQ(depth.BindPoint, 0u);
    CHECK_EQ(desc.BoundResources, 1u);

    ComPtr<ID3DBlob> assembly;
    const HRESULT disassembled = D3DDisassemble(ps->GetBufferPointer(), ps->GetBufferSize(),
        0, nullptr, assembly.GetAddressOf());
    CHECK(SUCCEEDED(disassembled));
    if (FAILED(disassembled))
        return;
    const std::string dxbc(static_cast<const char*>(assembly->GetBufferPointer()), assembly->GetBufferSize());
    CHECK(dxbc.find("discard_") != std::string::npos);
    CHECK(dxbc.find("ld_indexable") != std::string::npos || dxbc.find("\nld ") != std::string::npos);
}
} // namespace
