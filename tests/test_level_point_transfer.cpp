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

TEST(LevelPointTransfer, DefaultsOnForLiveGradedMainWithExactOptOut) {
    using namespace level_deferred;
    using level_view::mainParityRequested;
    CHECK(pointRawForView(mainParityRequested(L'\0', true), true, true));
    CHECK(pointRawForView(mainParityRequested(L'1', true), true, true));
    CHECK(pointRawForView(mainParityRequested(L'y', true), true, true));
    CHECK(!pointRawForView(mainParityRequested(L'0', true), true, true));
    CHECK(!pointRawForView(mainParityRequested(L'\0', false), true, true));
    CHECK(pointRawForView(mainParityRequested(L'1', false), true, true));
    CHECK(!pointRawForView(true, false, true));
    CHECK(!pointRawForView(true, true, false));
    CHECK_EQ(constants({}, 1920, 1080).pointRaw, 0u);
}

TEST(LevelPointTransfer, ShaderSelectsOnlyUnshadowedPointRgb) {
    static_assert(static_cast<uint32_t>(level_lighting::Kind::Point) == 1u);
    const std::string_view shader = level_deferred::source;
    CHECK(shader.find("bool isPoint = (kind == 1u);") != std::string_view::npos);
    CHECK(shader.find("(pointRaw == 1u && isPoint && lightShadow == 0u)") != std::string_view::npos);
    CHECK(shader.find("? lightColor : N7Linearize(lightColor)") != std::string_view::npos);
    CHECK(shader.find("att = pow(max(att, 0.0f), 2.2f);") != std::string_view::npos);
    CHECK(shader.find("att * gate * lightRgb * shadowLin * cookieLin") != std::string_view::npos);
}

TEST(LevelPointTransfer, AccumCompilesWithFlagInExistingConstantBuffer) {
    using Microsoft::WRL::ComPtr;
    const std::string shader = std::string(level_gbuffer::source) + "\n" + level_deferred::source;
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    ComPtr<ID3DBlob> bytecode, errors;
    const HRESULT compiled = D3DCompile(shader.data(), shader.size(), "r5_deferred",
        nullptr, nullptr, "PSAccum", "ps_5_0", flags, 0,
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
    CHECK(SUCCEEDED(constants->GetVariableByName("pointRaw")->GetDesc(&flag)));
    CHECK_EQ(flag.StartOffset, static_cast<UINT>(offsetof(level_deferred::Constants, pointRaw)));
    CHECK_EQ(flag.Size, 4u);
    CHECK((flag.uFlags & D3D_SVF_USED) != 0u);
}

} // namespace
