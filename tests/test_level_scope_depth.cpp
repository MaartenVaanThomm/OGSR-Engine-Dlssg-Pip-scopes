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
        CHECK_EQ(vertices[i].flags, level_scope_depth::kCircleMask);
    }
}

TEST(LevelScopeDepth, UnityAndDegenerateUvKeepClipPositions)
{
    auto input = inputTriangle();
    level_reticle::Params params{};
    params.pipParams = {1.f, 2.f, 0.f, 1.001f};
    auto vertices = level_scope_depth::glassTriangle(input.data(), params);
    CHECK_EQ(vertices[0].clip.z, input[0].hpos.z);
    CHECK_EQ(vertices[0].flags, 0u);

    params.pipParams.w = 2.f;
    input[2].tc0 = {0.5f, 0.f};
    vertices = level_scope_depth::glassTriangle(input.data(), params);
    CHECK_EQ(vertices[2].clip.x, input[2].hpos.x);
    CHECK_EQ(vertices[2].clip.y, input[2].hpos.y);
    CHECK_EQ(vertices[2].clip.z, input[2].hpos.z);
    CHECK_EQ(vertices[2].clip.w, input[2].hpos.w);
    CHECK_EQ(vertices[2].flags, level_scope_depth::kCircleMask);
}

TEST(LevelScopeDepth, PrimeAndRestoreUsePerDrawHudDepthEligibility)
{
    const auto input = inputTriangle();
    level_reticle::Draw generic{};
    generic.psVariant = level_reticle::PsVariant::Generic;
    generic.inputVertices.assign(input.begin(), input.end());
    generic.vertices.resize(3);
    auto susat = generic;
    susat.gsVariant = level_reticle::Variant::Susat;
    susat.psVariant = level_reticle::PsVariant::Susat;
    susat.hasHudGlassDepthPair = true;
    susat.params.pipParams = {1.f, 1.f, 0.f, 2.f};
    susat.params.eyecupCW = 2.f;
    susat.params.eyecupFitZ = 0.9f;
    auto elcan = generic;
    elcan.hasHudGlassDepthPair = true;
    elcan.inputVertices[0].hpos.z = 0.4f;
    auto marked = elcan;
    marked.inputVertices[2].tc0.x = 1.6f;
    auto unsupported = susat;
    unsupported.hasHudGlassDepthPair = false;

    level_reticle::Stream stream{};
    stream.active = true;
    stream.draws = {generic, susat, elcan, marked, unsupported};
    std::vector<level_scope_depth::Vertex> restore, prime;
    CHECK(level_scope_depth::hasPrimeDraws(stream));
    CHECK(level_scope_depth::buildVertices(stream, restore, &prime));
    CHECK_EQ(restore.size(), 9u);
    CHECK_EQ(prime.size(), 6u);
    if (restore.size() != 9 || prime.size() != 6)
        return;
    const float susatScale = 2.f * 0.9f * (0.5f / 0.48f);
    CHECK_NEAR(prime[0].clip.x, 0.5f - 1.5f * susatScale, 1e-6f);
    CHECK_NEAR(prime[0].clip.z, (0.9f - 0.3f * susatScale) * 0.5f, 1e-6f);
    CHECK_EQ(prime[3].clip.z, 0.4f);
    CHECK_EQ(restore[0].flags, 0u);
    CHECK_EQ(prime[0].flags, level_scope_depth::kPrimed | level_scope_depth::kCircleMask);
    CHECK_EQ(prime[3].flags, level_scope_depth::kPrimed);
    for (std::size_t i = 0; i < prime.size(); ++i)
    {
        CHECK_EQ(prime[i].clip.z, restore[i + 3].clip.z);
        CHECK_EQ(prime[i].flags, restore[i + 3].flags);
    }

    // The existing restore-only path still sees generic geometry only.
    CHECK(level_scope_depth::buildVertices(stream, restore));
    CHECK_EQ(restore.size(), 6u);
    stream.active = false;
    CHECK(!level_scope_depth::hasPrimeDraws(stream));
    CHECK(level_scope_depth::buildVertices(stream, restore, &prime));
    CHECK(prime.empty());
}

TEST(LevelScopeDepth, MatchesHudDepthStagesAndSkinningPerVisual)
{
    using level_reticle::HudDepthStages;
    using level_reticle::matchesHudGlassDepthPair;
    const HudDepthStages base{"3dss_base", "3dss_base", "3dss_base"};
    const HudDepthStages restore{"3dss_base_0", "3dss_base", "3dss_zwrite"};
    CHECK(matchesHudGlassDepthPair(base, restore, 0));
    CHECK(!matchesHudGlassDepthPair(restore, base, 0));
    CHECK(!matchesHudGlassDepthPair(base, base, 0));
    CHECK(!matchesHudGlassDepthPair(base, {}, 0));
    CHECK(!matchesHudGlassDepthPair(base, {"3dss_base_1", "3dss_base", "3dss_zwrite"}, 0));
    CHECK(!matchesHudGlassDepthPair(base, {"3dss_base_0", "3dss_reticle", "3dss_zwrite"}, 0));
    for (std::uint32_t influences = 1; influences <= 4; ++influences)
    {
        const auto vs = "3dss_base_" + std::to_string(influences);
        const HudDepthStages skinnedBase{vs, base.gs, base.ps};
        const HudDepthStages skinnedRestore{vs, restore.gs, restore.ps};
        CHECK(matchesHudGlassDepthPair(skinnedBase, skinnedRestore, influences));
        CHECK(!matchesHudGlassDepthPair(skinnedBase, skinnedRestore, influences - 1));
        CHECK(!matchesHudGlassDepthPair(skinnedBase, restore, influences));
    }
}

TEST(LevelScopeDepth, OnlyPrimedGlassSkipsRestoreForWinningHudIds)
{
    using namespace level_scope_depth;
    using level_scope_depth_shader::skipHudRestore;
    for (const std::uint32_t id : {0xE0000000u, 0xE0000001u, 0xF0000000u, 0xF0000123u})
    {
        CHECK(skipHudRestore(kPrimed, id));
        CHECK(skipHudRestore(kCircleMask | kPrimed, id));
        CHECK(!skipHudRestore(0u, id));
        CHECK(!skipHudRestore(kCircleMask, id));
    }
    for (const std::uint32_t id : {0u, 0x80000001u, 0xC0000001u})
        CHECK(!skipHudRestore(kPrimed, id));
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

    ComPtr<ID3DBlob> prime;
    if (!compile("PSPrime", "ps_5_0", prime))
        return;
    reflection.Reset();
    const HRESULT primeReflected = D3DReflect(prime->GetBufferPointer(), prime->GetBufferSize(),
        IID_PPV_ARGS(reflection.GetAddressOf()));
    CHECK(SUCCEEDED(primeReflected));
    if (FAILED(primeReflected))
        return;
    CHECK(SUCCEEDED(reflection->GetDesc(&desc)));
    CHECK_EQ(desc.OutputParameters, 0u); // Fixed-function raster depth.
    CHECK_EQ(desc.BoundResources, 0u);
    assembly.Reset();
    const HRESULT primeDisassembled = D3DDisassemble(prime->GetBufferPointer(), prime->GetBufferSize(),
        0, nullptr, assembly.GetAddressOf());
    CHECK(SUCCEEDED(primeDisassembled));
    if (SUCCEEDED(primeDisassembled))
    {
        const std::string primeDxbc(static_cast<const char*>(assembly->GetBufferPointer()),
            assembly->GetBufferSize());
        CHECK(primeDxbc.find("discard_") != std::string::npos);
    }

    ComPtr<ID3DBlob> hudRestore;
    if (!compile("PSRestoreHud", "ps_5_0", hudRestore))
        return;
    reflection.Reset();
    const HRESULT hudReflected = D3DReflect(hudRestore->GetBufferPointer(), hudRestore->GetBufferSize(),
        IID_PPV_ARGS(reflection.GetAddressOf()));
    CHECK(SUCCEEDED(hudReflected));
    if (FAILED(hudReflected))
        return;
    CHECK(SUCCEEDED(reflection->GetDesc(&desc)));
    CHECK_EQ(desc.OutputParameters, 1u);
    CHECK_EQ(desc.BoundResources, 2u);
    CHECK(SUCCEEDED(reflection->GetOutputParameterDesc(0, &output)));
    CHECK(output.SystemValueType == D3D_NAME_DEPTH);
    CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("hudIds", &depth)));
    CHECK(depth.Type == D3D_SIT_TEXTURE);
    CHECK(depth.Dimension == D3D_SRV_DIMENSION_TEXTURE2D);
    CHECK(depth.ReturnType == D3D_RETURN_TYPE_UINT);
    CHECK_EQ(depth.BindPoint, 1u);
}
} // namespace
