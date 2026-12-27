#include "mini_test.h"

#include "../ogsr_engine/Include/level_deferred_shader.h"
#include "../ogsr_engine/Include/level_view.h"

#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>

#include <string>
#include <string_view>

#pragma comment(lib, "d3dcompiler.lib")

namespace {

TEST(LevelHeightFog, FollowsLiveR4FlagForGradedMainWithExactOptOut) {
    using namespace level_deferred;
    using level_view::mainParityRequested;
    CHECK(heightFogForView(mainParityRequested(L'\0', true), true, true, true));
    CHECK(!heightFogForView(mainParityRequested(L'\0', true), true, true, false));
    CHECK(!heightFogForView(mainParityRequested(L'1', true), true, true, false));
    CHECK(!heightFogForView(mainParityRequested(L'0', true), true, true, true));
    CHECK(!heightFogForView(mainParityRequested(L'\0', false), true, true, true));
    CHECK(!heightFogForView(true, false, true, true));
    CHECK(!heightFogForView(true, true, false, true));
    const auto defaults = constants({}, 1920, 1080);
    CHECK_EQ(defaults.heightFog, 0u);
    CHECK_EQ(defaults.pointRaw, 0u);
}

TEST(LevelHeightFog, ResolveUsesWorldHeightAndChangesOnlyTheFogLerp) {
    const std::string_view shader = level_deferred::source;
    const auto fogStart = shader.find("float3 N8HeightFog(");
    const auto resolveStart = shader.find("float4 PSResolve(");
    CHECK(fogStart < resolveStart && resolveStart != std::string_view::npos);
    if (fogStart >= resolveStart || resolveStart == std::string_view::npos)
        return;
    const auto fog = shader.substr(fogStart, resolveStart - fogStart);
    const auto identity = fog.find("if (distanceFog <= 0.0f)\n        return scene;");
    const auto encode = fog.find("pow(scene, 1.0f / 2.2f)");
    CHECK(identity < encode && encode != std::string_view::npos);
    CHECK(fog.find("N7ToWorld(P - view[3].xyz).y") != std::string_view::npos);
    CHECK(fog.find("smoothstep(8.0f, -8.0f, worldY)") != std::string_view::npos);
    CHECK(fog.find("distanceFog + height * (distanceFog * 1.3f)") != std::string_view::npos);
    CHECK(fog.find("dot(N7SafeNorm(sunDirection.xyz), -normalize(P))") != std::string_view::npos);
    CHECK(fog.find("lerp(fog.rgb, sunColor.rgb, sunFacing)") != std::string_view::npos);
    CHECK(fog.find("lerp(fog.rgb, sunFog, height * 0.1f)") != std::string_view::npos);
    CHECK(fog.find("pow(lerp(encoded, fogColor, amount), 2.2f)") != std::string_view::npos);
    const auto resolve = shader.substr(resolveStart, shader.find("float4 PSDisplay(", resolveStart) - resolveStart);
    CHECK(resolve.find("if (heightFog == 1u)\n        scene = N8HeightFog(scene, P, fogF);") != std::string_view::npos);
    CHECK(resolve.find("else\n        scene = lerp(scene, N7Linearize(fog.rgb), fogF);") != std::string_view::npos);
    CHECK(resolve.find("return float4(scene, 1.0f);") != std::string_view::npos);
}

TEST(LevelHeightFog, ResolveCompilesWithFlagInExistingConstantBuffer) {
    using Microsoft::WRL::ComPtr;
    const std::string shader = std::string(level_gbuffer::source) + "\n" + level_deferred::source;
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    ComPtr<ID3DBlob> bytecode, errors;
    const HRESULT compiled = D3DCompile(shader.data(), shader.size(), "r5_deferred",
        nullptr, nullptr, "PSResolve", "ps_5_0", flags, 0,
        bytecode.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(compiled)) {
        mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) :
            "D3DCompile failed");
        return;
    }

    ComPtr<ID3D11ShaderReflection> reflection;
    const HRESULT reflected = D3DReflect(bytecode->GetBufferPointer(), bytecode->GetBufferSize(),
        IID_PPV_ARGS(reflection.GetAddressOf()));
    CHECK(SUCCEEDED(reflected));
    if (FAILED(reflected))
        return;

    D3D11_SHADER_INPUT_BIND_DESC binding{};
    CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("DeferredConstants", &binding)));
    CHECK(binding.Type == D3D_SIT_CBUFFER);
    CHECK_EQ(binding.BindPoint, 0u);

    auto* constants = reflection->GetConstantBufferByName("DeferredConstants");
    D3D11_SHADER_BUFFER_DESC buffer{};
    CHECK(SUCCEEDED(constants->GetDesc(&buffer)));
    CHECK_EQ(buffer.Size, static_cast<UINT>(sizeof(level_deferred::Constants)));

    D3D11_SHADER_VARIABLE_DESC flag{};
    CHECK(SUCCEEDED(constants->GetVariableByName("heightFog")->GetDesc(&flag)));
    CHECK_EQ(flag.StartOffset, static_cast<UINT>(offsetof(level_deferred::Constants, heightFog)));
    CHECK_EQ(flag.Size, 4u);
    CHECK((flag.uFlags & D3D_SVF_USED) != 0u);
}

} // namespace

// M3: R4 combine_1 alpha is fog^3, blended over the sky copy in gamma space.
TEST(LevelHeightFog, ResolveBlendsIntoSkyByFogCubed) {
    const std::string_view shader = level_deferred::source;
    CHECK(shader.find("Texture2D<float4> gSkyCopy : register(t16);") != std::string_view::npos);
    CHECK(shader.find("float toSky = saturate(pow(fogF, 3.0f));") != std::string_view::npos);
    CHECK(shader.find("if (skyBlend == 1u)") != std::string_view::npos);
}
