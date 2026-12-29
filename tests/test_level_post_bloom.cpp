#include "mini_test.h"

#include "../ogsr_engine/Include/level_grade_shader.h"
#include "../ogsr_engine/Include/level_post_bloom.h"
#include "../ogsr_engine/Include/level_post_bloom_shader.h"

#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <limits>
#include <string>
#include <string_view>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

namespace
{
using namespace level_post_bloom;

// For a zero bloom channel, only the graded-black input goes through the
// contrast boost, tonemap and sRGB conversion in R4's blend_soft.
float combinedBlack(const ColorGrade& grade, std::size_t channel)
{
    const float black = gradeBlack(grade)[channel];
    const float boosted = std::pow(black, 1.42857f) * 0.18f / std::pow(0.18f, 1.42857f);
    return std::pow(boosted / (1.f + boosted), 0.45454545f);
}

TEST(LevelPostBloom, PyramidInputsMatchScreenVertexSignature)
{
    constexpr std::string_view build{level_post_bloom_shader::source};
    constexpr std::string_view downsample{level_post_bloom_shader::downsample};
    CHECK(build.find("float4 position : SV_Position;\n    float2 uv : TEXCOORD0;") != std::string_view::npos);
    constexpr std::string_view upsample{level_post_bloom_shader::upsample};
    constexpr std::string_view signature{"PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0)"};
    CHECK(downsample.find(signature) != std::string_view::npos);
    CHECK(upsample.find(signature) != std::string_view::npos);
    constexpr std::string_view combine{level_post_bloom_shader::combine};
    CHECK(combine.find(signature) != std::string_view::npos);
}

Microsoft::WRL::ComPtr<ID3D11ShaderReflection> compileAndReflect(std::string_view source, const char* name,
    std::string_view vertexSource = {})
{
    using Microsoft::WRL::ComPtr;
    constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3 |
        D3DCOMPILE_WARNINGS_ARE_ERRORS;
    const auto compile = [&](std::string_view shader, const char* entry, const char* profile, ComPtr<ID3DBlob>& bytecode) {
        ComPtr<ID3DBlob> errors;
        const HRESULT hr = D3DCompile(shader.data(), shader.size(), name,
            nullptr, nullptr, entry, profile, flags, 0, bytecode.GetAddressOf(), errors.GetAddressOf());
        if (FAILED(hr))
            mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) :
                "D3DCompile failed");
        return SUCCEEDED(hr);
    };
    ComPtr<ID3DBlob> vs, ps;
    if (!compile(vertexSource.empty() ? source : vertexSource, "VSMain", "vs_5_0", vs) ||
        !compile(source, "PSMain", "ps_5_0", ps))
        return {};

    ComPtr<ID3D11ShaderReflection> reflection;
    const HRESULT reflected = D3DReflect(ps->GetBufferPointer(), ps->GetBufferSize(),
        IID_PPV_ARGS(reflection.GetAddressOf()));
    CHECK(SUCCEEDED(reflected));
    return reflection;
}

TEST(LevelPostBloom, MainAcesGradeCompilesWithExistingRootConstants)
{
    const auto reflection = compileAndReflect(level_grade_shader::source, "level_grade_shader.h");
    if (!reflection)
        return;

    auto* const constants = reflection->GetConstantBufferByName("GradeConstants");
    D3D11_SHADER_BUFFER_DESC buffer{};
    const HRESULT described = constants->GetDesc(&buffer);
    CHECK(SUCCEEDED(described));
    if (FAILED(described))
        return;
    CHECK_EQ(buffer.Size, 80u);

    D3D11_SHADER_VARIABLE_DESC mainAces{};
    CHECK(SUCCEEDED(constants->GetVariableByName("useMainAces")->GetDesc(&mainAces)));
    CHECK_EQ(mainAces.StartOffset, 44u);
    CHECK_EQ(mainAces.Size, 4u);
    CHECK((mainAces.uFlags & D3D_SVF_USED) != 0u);
}

TEST(LevelPostBloom, BuildResponseDefaultsToMapBeforeBlurForLiveMainAces)
{
    for (const std::wstring_view value : {L"", L"00", L"01", L"02", L"10", L"20", L" 1", L"2 ", L"3"})
    {
        CHECK(parseResponseMode(value, true) == ResponseMode::mapBeforeBlur);
        CHECK(parseResponseMode(value, false) == ResponseMode::linear);
    }
    for (const bool liveDefault : {false, true})
    {
        CHECK(parseResponseMode(L"0", liveDefault) == ResponseMode::linear);
        CHECK(parseResponseMode(L"1", liveDefault) == ResponseMode::mapAfterBlur);
        CHECK(parseResponseMode(L"2", liveDefault) == ResponseMode::mapBeforeBlur);
    }

    constexpr float applied = 2.75f;
    const auto defaultMode = parseResponseMode(L"", true);
    CHECK(selectBuildResponse(defaultMode, true, false, applied).mode == ResponseMode::mapBeforeBlur);
    CHECK(selectBuildResponse(defaultMode, false, false, applied).mode == ResponseMode::linear);
    CHECK(selectBuildResponse(defaultMode, true, true, applied).mode == ResponseMode::linear);
    const auto linear = selectBuildResponse(parseResponseMode(L"0", true), true, false, applied);
    CHECK(linear.mode == ResponseMode::linear);
    CHECK(!linear.mapsInBuild());
    CHECK_EQ(linear.exposureScale, 1.f);
    for (const auto mode : {ResponseMode::mapAfterBlur, ResponseMode::mapBeforeBlur})
    {
        const auto active = selectBuildResponse(mode, true, false, applied);
        CHECK(active.mode == mode);
        CHECK(active.mapsInBuild() == (mode == ResponseMode::mapAfterBlur));
        CHECK_EQ(active.exposureScale, applied);

        for (const auto response : {selectBuildResponse(mode, false, false, applied),
                 selectBuildResponse(mode, true, true, applied)})
        {
            CHECK(response.mode == ResponseMode::linear);
            CHECK(!response.mapsInBuild());
            CHECK_EQ(response.exposureScale, 1.f);
        }
    }
}

TEST(LevelPostBloom, ValidatesAcesGradeInputs)
{
    ColorGrade grade{0.8f, 0.6f, {0.4f, 0.6f, 0.5f}, true};
    CHECK(valid(grade));
    grade.color[1] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!valid(grade));
    grade.color[1] = 0.6f;
    grade.exposure = std::numeric_limits<float>::infinity();
    CHECK(!valid(grade));
    grade.exposure = 0.8f;
    grade.saturation = std::numeric_limits<float>::quiet_NaN();
    CHECK(!valid(grade));
}

TEST(LevelPostBloom, BloomSourceMapCompilesAndMatchesRootConstants)
{
    const auto reflection = compileAndReflect(level_post_bloom_shader::map, "level_post_bloom_shader.h",
        level_post_bloom_shader::source);
    if (!reflection)
        return;

    auto* const constants = reflection->GetConstantBufferByName("MapConstants");
    D3D11_SHADER_BUFFER_DESC buffer{};
    const HRESULT described = constants->GetDesc(&buffer);
    CHECK(SUCCEEDED(described));
    if (FAILED(described))
        return;
    CHECK_EQ(buffer.Size, static_cast<UINT>(mapConstantCount * sizeof(float)));

    struct ExpectedConstant { const char* name; UINT offset; UINT size; };
    for (const auto& field : {ExpectedConstant{"gradeColor", 0u, 12u}, {"gradeExposure", 12u, 4u},
             {"gradeSaturation", 16u, 4u}, {"responseExposureScale", 20u, 4u}})
    {
        D3D11_SHADER_VARIABLE_DESC variable{};
        CHECK(SUCCEEDED(constants->GetVariableByName(field.name)->GetDesc(&variable)));
        CHECK_EQ(variable.StartOffset, field.offset);
        CHECK_EQ(variable.Size, field.size);
        CHECK((variable.uFlags & D3D_SVF_USED) != 0u);
    }

    D3D11_SHADER_INPUT_BIND_DESC scene{};
    CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("postLensScene", &scene)));
    CHECK_EQ(scene.BindPoint, 0u);
    CHECK(scene.Type == D3D_SIT_TEXTURE);
}

TEST(LevelPostBloom, LensMapReflectsShaftsAndDisplayInputs)
{
    const std::string source = std::string("#define R5_SHAFTS_TERM 1\n") + level_post_bloom_shader::map;
    const auto reflection = compileAndReflect(source, "lens_map", level_post_bloom_shader::source);
    if (!reflection)
        return;

    UINT slot = 0;
    for (const char* name : {"postLensScene", "shaftsTerm", "lensBack", "lensScope1", "lensScope2"})
    {
        D3D11_SHADER_INPUT_BIND_DESC texture{};
        CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName(name, &texture)));
        CHECK_EQ(texture.BindPoint, slot);
        CHECK(texture.Type == D3D_SIT_TEXTURE);
        ++slot;
    }
    auto* const constants = reflection->GetConstantBufferByName("MapConstants");
    UINT offset = 24;
    for (const char* name : {"lensExposure", "lensDisplayInput"})
    {
        D3D11_SHADER_VARIABLE_DESC field{};
        CHECK(SUCCEEDED(constants->GetVariableByName(name)->GetDesc(&field)));
        CHECK_EQ(field.StartOffset, offset);
        CHECK_EQ(field.Size, 4u);
        CHECK((field.uFlags & D3D_SVF_USED) != 0u);
        offset += 4;
    }
}

TEST(LevelPostBloom, CompiledWorkBypassesMappingOnlyAtCoveredPixels)
{
    const std::string_view source = level_post_bloom_shader::map;
    const auto compiled = source.find("if (lensDisplayInput == 2u)");
    const auto coverage = source.find("if (work.a > 0.0f)", compiled);
    const auto work = source.find("return float4(work.rgb, 1.0f);", coverage);
    const auto map = source.find("float3 display = r4MainAcesDisplay", work);
    CHECK(compiled < coverage);
    CHECK(coverage < work);
    CHECK(work < map);
    CHECK(map < source.find("else if (lensDisplayInput == 1u)", map));
    CHECK(source.find("else if (lensDisplayInput == 1u)", map) != std::string_view::npos);
}

TEST(LevelPostBloom, BuildResponseCompilesAndMatchesRootConstants)
{
    const auto reflection = compileAndReflect(level_post_bloom_shader::source, "level_post_bloom_shader.h");
    if (!reflection)
        return;

    D3D11_SHADER_INPUT_BIND_DESC binding{};
    CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("restoredDepth", &binding)));
    CHECK_EQ(binding.BindPoint, 3u);
    CHECK(SUCCEEDED(reflection->GetResourceBindingDescByName("glassBack", &binding)));
    CHECK_EQ(binding.BindPoint, 4u);

    auto* const constants = reflection->GetConstantBufferByName("BloomConstants");
    D3D11_SHADER_BUFFER_DESC buffer{};
    const HRESULT described = constants->GetDesc(&buffer);
    CHECK(SUCCEEDED(described));
    if (FAILED(described))
        return;
    CHECK_EQ(buffer.Size, static_cast<UINT>(buildConstantCount * sizeof(float)));

    struct ExpectedConstant { const char* name; UINT offset; UINT size; };
    for (const auto& field : {ExpectedConstant{"threshold", 0u, 4u}, {"skyIntensity", 4u, 4u},
             {"skyEpsilon", 8u, 4u}, {"responseActive", 12u, 4u}, {"gradeColor", 16u, 12u},
             {"gradeExposure", 28u, 4u}, {"gradeSaturation", 32u, 4u}, {"responseExposureScale", 36u, 4u}})
    {
        D3D11_SHADER_VARIABLE_DESC variable{};
        CHECK(SUCCEEDED(constants->GetVariableByName(field.name)->GetDesc(&variable)));
        CHECK_EQ(variable.StartOffset, field.offset);
        CHECK_EQ(variable.Size, field.size);
        CHECK((variable.uFlags & D3D_SVF_USED) != 0u);
    }
}

TEST(LevelPostBloom, AppliesSkyBeforePowAndAddsEmissionAfterward)
{
    const Settings settings{SettingsSource::console, 2.f, 7.f, 0.5f};
    const Pixel scene{0.8f, -0.5f, 0.25f, 0.9f};
    const Pixel emissive{0.1f, 0.2f, 0.3f, 0.8f};
    const auto sky = buildPixel(settings, scene, emissive, skyEpsilon);
    CHECK_NEAR(sky[0], 0.26f, 1e-6);
    CHECK_NEAR(sky[1], 0.2625f, 1e-6);
    CHECK_NEAR(sky[2], 0.315625f, 1e-6);
    CHECK_NEAR(sky[3], 0.6f, 1e-6);

    const auto geometry = buildPixel(settings, scene, emissive, 0.00101f);
    CHECK_NEAR(geometry[0], 0.74f, 1e-6);
    CHECK_NEAR(geometry[1], 0.45f, 1e-6);
    CHECK_NEAR(geometry[3], sky[3], 1e-6);
}

TEST(LevelPostBloom, SaturatesOnlyBuildRgb)
{
    const Settings settings{SettingsSource::environment, 3.f, 10.f, 0.25f};
    const Pixel scene{2.f, 0.25f, 0.25f, 10.f};
    const Pixel emissive{0.75f, 0.75f, 1.f, 0.f};
    const auto sky = buildPixel(settings, scene, emissive, 0.f);
    CHECK_EQ(sky[0], 0.875f); // A UNORM clamp on Blur2 before the draw would yield 0.765625.
    CHECK_EQ(sky[2], 1.f);
    CHECK_EQ(sky[3], 2.5f);
    const auto geometry = buildPixel(settings, scene, emissive, 2.f);
    CHECK_EQ(geometry[0], 1.f);
    CHECK_EQ(scene[0], 2.f);
    CHECK_EQ(geometry[3], 2.5f);
}

TEST(LevelPostBloom, SamplesPointPositionZAndBilinearEmission)
{
    constexpr Extent display{5, 3};
    constexpr Extent render{4, 2};
    static_assert(buildExtent(display).width == 2 && buildExtent(display).height == 1);
    const Settings settings{SettingsSource::console, 2.f, 1.f, 0.f};
    const std::array<Pixel, 2> scene{{{0.5f, 0.5f, 0.5f, 0.f}, {0.5f, 0.5f, 0.5f, 0.f}}};
    std::array<Pixel, 8> emission{};
    emission[0][0] = 0.5f;
    emission[1][0] = 0.5f;
    emission[2][1] = 1.f;
    std::array<Pixel, 8> position{};
    position[5] = {0.f, 0.f, 1.f, 0.f};
    position[7] = {1.f, 1.f, 0.f, 1.f};
    const auto pixels = referenceBuild(display, render, settings, scene, emission, position);
    CHECK_EQ(pixels.size(), std::size_t{2});
    CHECK_EQ(pixels.at(0)[0], 0.5f);
    CHECK_EQ(pixels.at(0)[1], 0.25f);
    CHECK_EQ(pixels.at(0)[3], 0.25f);
    CHECK_EQ(pixels.at(1)[0], 0.f);
    CHECK_EQ(pixels.at(1)[1], 0.25f);
    CHECK_EQ(pixels.at(1)[3], 0.25f);
}

TEST(LevelPostBloom, WrapsLinearEmissionAtDifferentInputExtents)
{
    constexpr Extent display{8, 2};
    constexpr Extent render{2, 1};
    const Settings settings{SettingsSource::console, 1.f, 1.f, 0.f};
    const std::array<Pixel, 4> scene{};
    const std::array<Pixel, 2> emission{{{}, {1.f, 0.f, 0.f, 0.f}}};
    const std::array<Pixel, 2> position{};
    const auto pixels = referenceBuild(display, render, settings, scene, emission, position);
    CHECK_EQ(pixels.size(), std::size_t{4});
    CHECK_EQ(pixels.at(0)[0], 0.25f);
    CHECK_EQ(pixels.at(3)[0], 0.75f);
}

TEST(LevelPostBloom, RejectsUnavailableSettingsAndMissingInputPlanes)
{
    const Settings settings{SettingsSource::console, 2.f, 1.f, 0.5f};
    const Settings missing{SettingsSource::missingEnvironment};
    const Settings invalid{SettingsSource::environment, std::numeric_limits<float>::infinity(), 1.f, 0.5f};
    const std::array<Pixel, 1> scene{};
    const std::array<Pixel, 4> full{};
    CHECK(!valid(Settings{}));
    CHECK(!valid(missing));
    CHECK(!valid(invalid));
    CHECK(referenceBuild({2, 2}, {2, 2}, settings, scene, {}, full).empty());
    CHECK(referenceBuild({2, 2}, {2, 2}, settings, scene, full, {}).empty());
    CHECK(referenceBuild({1, 2}, {2, 2}, settings, scene, full, full).empty());
}

TEST(LevelPostBloom, DownsampleChainStartsAtBuildSizeAndUsesFractionalBlurSetup)
{
    const auto passes = makeDownsamplePasses({2561, 1440}, 1.7f).value();
    constexpr std::array<std::uint32_t, 6> widths{1280, 640, 320, 160, 80, 40};
    constexpr std::array<std::uint32_t, 6> heights{720, 360, 180, 90, 45, 22};
    for (std::size_t i = 0; i < passes.size(); ++i)
    {
        const auto& pass = passes[i];
        const std::size_t source = i == 0 ? 0 : i - 1;
        CHECK_EQ(pass.sourceExtent.width, widths[source]);
        CHECK_EQ(pass.sourceExtent.height, heights[source]);
        CHECK_EQ(pass.destinationExtent.width, widths[i]);
        CHECK_EQ(pass.destinationExtent.height, heights[i]);
        CHECK_EQ(pass.blurSetup[2], 0.f);
        CHECK_EQ(pass.blurSetup[3], 1.7f);
    }
    CHECK_EQ(passes.front().blurSetup[0], 1280.5f);
    CHECK_EQ(passes.back().blurSetup[0], 40.015625f);
    CHECK_EQ(passes.back().blurSetup[1], 22.5f);
    CHECK(!makeDownsamplePasses({63, 1440}, 1.f));
    CHECK(!makeDownsamplePasses({2560, 63}, 1.f));
    CHECK(!makeDownsamplePasses({2560, 1440}, std::numeric_limits<float>::quiet_NaN()));
    CHECK(referenceDownsample(passes.front(), {}).empty());
}

TEST(LevelPostBloom, DownsampleSameSizeImpulseUsesLiveRadiusAndClamp)
{
    const auto wide = makeDownsamplePasses({128, 128}, 2.f).value();
    const auto tight = makeDownsamplePasses({128, 128}, 0.f).value();
    std::vector<Pixel> source(64 * 64);
    source[0] = {4.f, 2.f, -2.f, 8.f};
    const auto filtered = referenceDownsample(wide.front(), source);
    const auto unshifted = referenceDownsample(tight.front(), source);
    CHECK_EQ(unshifted.at(0)[0], 4.f);
    CHECK_EQ(unshifted.at(65)[3], 0.f);
    CHECK_EQ(filtered.at(0)[0], 2.5f); // Center and one clamped diagonal contribute.
    CHECK_EQ(filtered.at(0)[2], -1.25f);
    CHECK_EQ(filtered.at(0)[3], 5.f);
    CHECK_EQ(filtered.at(1)[1], 0.25f);
    CHECK_EQ(filtered.at(65)[3], 1.f);
    CHECK_EQ(filtered.at(63)[0], 0.f);
}

TEST(LevelPostBloom, DownsamplePropagatesAnIndependentHighlightChangeThroughAllSixDraws)
{
    const auto passes = makeDownsamplePasses({128, 128}, 0.f).value();
    std::vector<Pixel> base(64 * 64, Pixel{0.25f, 0.5f, 0.f, 1.f});
    auto changed = base;
    changed[0] = {32.25f, 0.5f, 0.f, 65.f};
    // At radius zero the same-size draw preserves the impulse, and each
    // subsequent 2x reduction takes the mean of four source texels.
    constexpr std::array<float, 6> expectedDelta{32.f, 8.f, 2.f, 0.5f, 0.125f, 0.03125f};
    for (std::size_t i = 0; i < passes.size(); ++i)
    {
        base = referenceDownsample(passes[i], base);
        changed = referenceDownsample(passes[i], changed);
        CHECK_EQ(base.at(0)[0], 0.25f);
        CHECK_EQ(changed.at(0)[0] - base.at(0)[0], expectedDelta[i]);
        CHECK_EQ(changed.at(0)[1], 0.5f);
        CHECK_EQ(changed.at(0)[3] - base.at(0)[3], 2.f * expectedDelta[i]);
        CHECK_EQ(changed.back()[0], 0.25f);
    }
}

TEST(LevelPostBloom, DownsampleOddExtentUsesIntegerPixelCentersAndFractionalOffsets)
{
    const auto passes = makeDownsamplePasses({129, 65}, 2.f).value();
    std::vector<Pixel> source(64 * 32);
    source[0][0] = 8.f;
    const auto result = referenceDownsample(passes.front(), source);
    // At (0,0), all four corner taps cover some of the impulse. At (1,1),
    // only the upper-left tap covers it, by these two interpolant weights.
    CHECK_NEAR(result.at(0)[0], 4.f + (1.f + 1.f / 129.f) * (1.f + 1.f / 65.f), 1e-6);
    CHECK_NEAR(result.at(65)[0], (128.f / 129.f) * (64.f / 65.f), 1e-6);
    CHECK_EQ(result.at(63)[0], 0.f);
}

TEST(LevelPostBloom, UpsampleUsesR4BindingsAndFractionalConstantsForFiveDraws)
{
    const auto passes = makeUpsamplePasses({2561, 1441}, 1.7f).value();
    // R4 pairs: (down64, down64), (down32, up32), (down16, up16),
    // (down8, up8), (down4, up4), ordered as (s_downsample, s_bloom).
    constexpr std::array<std::size_t, 5> downsampleIndices{5, 4, 3, 2, 1};
    constexpr std::array<std::uint32_t, 5> widths{80, 160, 320, 640, 1280};
    constexpr std::array<std::uint32_t, 5> heights{45, 90, 180, 360, 720};
    for (std::size_t i = 0; i < passes.size(); ++i)
    {
        const auto& pass = passes[i];
        CHECK_EQ(pass.downsampleIndex, downsampleIndices[i]);
        CHECK_EQ(pass.bloomExtent.width, i == 0 ? 40u : widths[i - 1]);
        CHECK_EQ(pass.bloomExtent.height, i == 0 ? 22u : heights[i - 1]);
        CHECK_EQ(pass.downsampleExtent.width, i == 0 ? 40u : widths[i - 1]);
        CHECK_EQ(pass.downsampleExtent.height, i == 0 ? 22u : heights[i - 1]);
        CHECK_EQ(pass.destinationExtent.width, widths[i]);
        CHECK_EQ(pass.destinationExtent.height, heights[i]);
        CHECK_EQ(pass.blurSetup[2], 0.f);
        CHECK_EQ(pass.blurSetup[3], 1.7f);
    }
    CHECK_EQ(passes.front().blurSetup[0], 80.03125f);
    CHECK_EQ(passes.front().blurSetup[1], 45.03125f);
    CHECK_EQ(passes.back().blurSetup[0], 1280.5f);
    CHECK_EQ(passes.back().blurSetup[1], 720.5f);
    CHECK(!makeUpsamplePasses({63, 1440}, 1.f));
    CHECK(!makeUpsamplePasses({2560, 63}, 1.f));
    CHECK(!makeUpsamplePasses({2560, 1440}, std::numeric_limits<float>::quiet_NaN()));
    CHECK(referenceUpsample(passes.front(), {}, {}).empty());
}

TEST(LevelPostBloom, UpsampleUsesNineBloomTapsAndFourAxialDownsampleTaps)
{
    const UpsamplePass pass{0, {3, 3}, {3, 3}, {3, 3}, {3.f, 3.f, 0.f, 1.f}};
    std::array<Pixel, 9> bloom;
    bloom.fill({0.f, 0.f, 2.f, -1.f});
    bloom[0][0] = 0.5f; // Diagonal bloom tap.
    bloom[4][0] = 0.25f; // Center bloom tap.
    std::array<Pixel, 9> downsample{};
    downsample[0][1] = 8.f; // Diagonal and center are excluded from this input.
    downsample[4][1] = 8.f;
    downsample[1][1] = 0.25f;
    downsample[3][1] = 0.5f;
    downsample[5][1] = 0.75f;
    downsample[7][1] = 1.f;
    const auto result = referenceUpsample(pass, bloom, downsample);
    CHECK_NEAR(result.at(4)[0], 0.75f / 13.f, 1e-6);
    CHECK_NEAR(result.at(4)[1], 2.5f / 13.f, 1e-6);
    CHECK_EQ(result.at(4)[2], 1.f);
    CHECK_EQ(result.at(4)[3], 0.f);
}

TEST(LevelPostBloom, UpsamplePropagatesChangesFromBothInputsAcrossTheChain)
{
    const auto downs = makeDownsamplePasses({128, 128}, 0.f).value();
    const auto ups = makeUpsamplePasses({128, 128}, 0.f).value();
    std::array<std::vector<Pixel>, downsampleDivisors.size()> downsample;
    for (std::size_t i = 0; i < downs.size(); ++i)
        downsample[i].resize(downs[i].destinationExtent.pixelCount());
    for (auto& pixel : downsample.back())
        pixel[0] = 0.5f;
    for (auto& pixel : downsample[2])
        pixel[1] = 0.75f;

    std::vector<Pixel> previous;
    float expectedRed = 0.5f;
    float expectedGreen = 0.f;
    for (std::size_t i = 0; i < ups.size(); ++i)
    {
        const auto& pass = ups[i];
        const auto& detail = downsample[pass.downsampleIndex];
        previous = referenceUpsample(pass, i == 0 ? detail : previous, detail);
        if (i != 0)
            expectedRed *= 9.f / 13.f;
        expectedGreen *= 9.f / 13.f;
        if (i == 3)
            expectedGreen += 3.f / 13.f;
        CHECK_NEAR(previous.at(0)[0], expectedRed, 1e-6);
        CHECK_NEAR(previous.back()[1], expectedGreen, 1e-6);
    }
}

TEST(LevelPostBloom, UpsampleOddExtentUsesIntegerPixelCentersAndFractionalOffsets)
{
    const auto wide = makeUpsamplePasses({129, 65}, 1.f).value();
    const auto tight = makeUpsamplePasses({129, 65}, 0.f).value();
    const auto& pass = wide.back();
    std::vector<Pixel> bloom(pass.bloomExtent.pixelCount());
    std::vector<Pixel> detail(pass.downsampleExtent.pixelCount());
    detail[0][0] = 1.f;
    const auto filtered = referenceUpsample(pass, bloom, detail);
    const auto unshifted = referenceUpsample(tight.back(), bloom, detail);
    CHECK_EQ(filtered.size(), std::size_t{64 * 32});
    CHECK_NEAR(filtered.at(0)[0], (3.5f + 0.5f / 129.f + 0.5f / 65.f) / 13.f, 1e-6);
    // At (1, 0), the source center is (0.25, -0.25); axial offsets are
    // (64/129, 32/65) source texels. Linear-clamp contributions from the
    // impulse at (0, 0) are 1, 0.75 - 64/129, 0.75, and
    // 0.75 * (1.25 - 32/65), respectively. With radius zero all four are 0.75.
    CHECK_NEAR(filtered.at(1)[0], (3.4375f - 64.f / 129.f - 24.f / 65.f) / 13.f, 1e-6);
    CHECK_EQ(filtered.at(63)[0], 0.f);
    CHECK_NEAR(unshifted.at(0)[0], 4.f / 13.f, 1e-6);
    CHECK_NEAR(unshifted.at(1)[0], 3.f / 13.f, 1e-6);
}

TEST(LevelPostBloom, CombineOffsetsUseDisplayScreenResAndLinearClamp)
{
    Settings settings{SettingsSource::console, 2.f, 4.f, 0.5f};
    settings.screenRes = {9, 11};
    settings.vibrance = 1.f;
    constexpr Extent extent{4, 5};
    std::array<Pixel, 20> up2{};
    up2[3 * 4 + 2][0] = 0.25f;
    up2[0][1] = -0.16f;
    up2[2 * 4 + 1][2] = 0.36f;
    const auto combined = referenceCombine(extent, settings, up2);
    CHECK_EQ(combined.size(), std::size_t{20});

    // At the first pixel the red tap lies at (2, 5.3*5/11) in source texels.
    // At the last pixel the blue tap lies at (3-3.2*4/9, 4-4.1*5/11).
    const float red = 0.25f * (5.3f * 5.f / 11.f - 2.f);
    const float blue = 0.36f * (3.2f * 4.f / 9.f - 1.f) * (4.1f * 5.f / 11.f - 1.f);
    const std::array<Pixel, 1> uniform{{{red, 0.16f, blue, 0.f}}};
    const auto expected = referenceCombine({1, 1}, settings, uniform).at(0);
    CHECK_NEAR(combined.at(0)[0], expected[0], 1e-6);
    CHECK_NEAR(combined.at(0)[1], expected[1], 1e-6);
    CHECK_NEAR(combined.back()[2], expected[2], 1e-6);
    CHECK_NEAR(combined.at(0)[2], combinedBlack(settings.grade, 2), 1e-6);
    CHECK_NEAR(combined.back()[0], combinedBlack(settings.grade, 0), 1e-6);
    CHECK_EQ(combined.at(0)[3], 1.f);
}

TEST(LevelPostBloom, CombineUsesEmissiveAlphaExposureVibranceAndSoftBlend)
{
    Settings settings{SettingsSource::environment, 2.f, 4.f, 0.5f};
    settings.screenRes = {2, 2};
    settings.vibrance = 1.f;
    const std::array<Pixel, 1> plain{{{0.25f, 0.f, 0.f, 0.f}}};
    const std::array<Pixel, 1> emissive{{{0.25f, 0.f, 0.f, 1.f}}};
    const auto base = referenceCombine({1, 1}, settings, plain).at(0);
    const auto boosted = referenceCombine({1, 1}, settings, emissive).at(0);
    CHECK_NEAR(base[0], 0.4929f, 3e-4);
    CHECK(boosted[0] > base[0]);
    CHECK_NEAR(boosted[1], combinedBlack(settings.grade, 1), 1e-6);
    CHECK_EQ(boosted[3], 1.f);

    settings.exposure = 11.2f;
    const auto white = referenceCombine({1, 1}, settings, emissive).at(0);
    CHECK_NEAR(white[0], 0.998187f, 1e-5); // blend_soft floors the inverse-map denominator at 0.004.

    settings.exposure = 2.f;
    const auto dimmed = referenceCombine({1, 1}, settings, emissive).at(0);
    CHECK_NEAR(dimmed[0], base[0], 1e-6);
    settings.vibrance = 0.f;
    const auto gray = referenceCombine({1, 1}, settings, emissive).at(0);
    CHECK_NEAR(gray[0], gray[1], 1e-6);
    CHECK_NEAR(gray[1], gray[2], 1e-6);
    CHECK(gray[0] < dimmed[0]);

    // The mask-off blend still evaluates R4's LMT on its black input.
    const std::array<Pixel, 1> black{};
    settings.grade.exposure = 0.5f;
    CHECK(referenceCombine({1, 1}, settings, black).at(0)[0] > 0.f);
}

TEST(LevelPostBloom, CombineClampsNegativeAcesGradedBlackBeforeFractionalPower)
{
    Settings settings{SettingsSource::console, 2.f, 1.f, 0.5f};
    settings.screenRes = {2, 2};
    settings.vibrance = 1.f;
    settings.grade = {1.f, 1.f, {0.f, 0.5f, 0.5f}, true};
    CHECK(gradeBlack(settings.grade)[2] < 0.f);

    const std::array<Pixel, 1> up2{};
    const auto combined = referenceCombine({1, 1}, settings, up2);
    CHECK_EQ(combined.size(), std::size_t{1});
    for (const float channel : combined.at(0))
        CHECK(std::isfinite(channel));
    CHECK_EQ(combined.at(0)[2], 0.f);
}

TEST(LevelPostBloom, NeutralGradeKeepsBlackNearZeroWhileExposureCanLiftIt)
{
    ColorGrade grade{};
    for (const float channel : gradeBlack(grade))
        CHECK_NEAR(channel, 0.f, 1e-7);
    grade.exposure = 0.5f;
    for (const float channel : gradeBlack(grade))
        CHECK(channel > 1e-7f);
}

TEST(LevelPostBloom, GradeConsumptionUsesCombine2Gates)
{
    CHECK(consumeSkipReason({1.f, 0.f, 0}, nullptr) == nullptr);
    CHECK(consumeSkipReason({0.999f, 0.2f, 0}, nullptr) == nullptr);
    CHECK_EQ(std::string_view(consumeSkipReason({1.f, 0.2f, 0}, nullptr)), "fake_scope");
    CHECK_EQ(std::string_view(consumeSkipReason({0.f, 0.f, 1}, nullptr)), "nvg");
    CHECK_EQ(std::string_view(consumeSkipReason({0.f, 0.f, 3}, nullptr)), "nvg");
    CHECK_EQ(std::string_view(consumeSkipReason({}, "disabled")), "disabled");
}

TEST(LevelPostBloom, GradeSamplesCombineRgbaAtOddDisplayPixelCenters)
{
    const Extent display{5, 3};
    const std::vector<Pixel> scene(display.pixelCount(), Pixel{0.f, 0.f, 0.f, 0.75f});
    const std::array<Pixel, 2> combine{{{1.f, 0.5f, 0.f, 0.f}, {0.f, 0.5f, 1.f, 1.f}}};
    const auto graded = referenceGrade(display, scene, 2.f, {2, 1}, combine, {});
    CHECK_EQ(graded.size(), display.pixelCount());
    CHECK_NEAR(graded.at(0)[0], 0.f, 1e-6);
    CHECK_NEAR(graded.at(0)[1], 0.f, 1e-6);
    CHECK_NEAR(graded.at(0)[2], 0.f, 1e-6);

    // Middle pixel samples the average RGBA, then multiplies RGB by sampled alpha.
    const float middleLinear = std::pow(0.25f, 2.2f);
    const float middleCode = level_grade::encodeSrgb(middleLinear / (1.f + middleLinear));
    for (std::size_t channel = 0; channel < 3; ++channel)
        CHECK_NEAR(graded.at(2)[channel], middleCode, 1e-6);
    CHECK_NEAR(graded.back()[2], level_grade::encodeSrgb(0.5f), 1e-6);
    CHECK_EQ(graded.back()[3], 0.75f);
}

TEST(LevelPostBloom, GradeAddsLmtBloomToExposedSceneBeforeOneDisplayMap)
{
    const Extent display{2, 2};
    const std::vector<Pixel> scene(display.pixelCount(), Pixel{0.25f, -0.5f, 3.f, 1.f});
    const std::array<Pixel, 1> combine{{{0.5f, 0.f, 0.f, 1.f}}};
    const auto base = referenceGrade(display, scene, 2.f, {}, {}, {}).at(0);
    CHECK_NEAR(base[0], level_grade::encodeSrgb(1.f / 3.f), 1e-6);
    CHECK_EQ(base[1], 0.f);
    CHECK_NEAR(base[2], level_grade::encodeSrgb(6.f / 7.f), 1e-6);

    const float reduce = 0.18f / std::pow(0.18f, 0.7f);
    const float boost = 0.18f / std::pow(0.18f, 1.42857f);
    const float total = (std::pow(0.5f, 0.7f) + std::pow(0.5f, 2.2f * 0.7f)) * reduce;
    const float exposed = std::pow(total, 1.42857f) * boost;
    const auto neutral = referenceGrade(display, scene, 2.f, {1, 1}, combine, {}).at(0);
    CHECK_NEAR(neutral[0], level_grade::encodeSrgb(exposed / (1.f + exposed)), 1e-6);
    CHECK_NEAR(neutral[1], 0.f, 1e-9);
    CHECK_NEAR(neutral[2], base[2], 2e-6);

    const ColorGrade aces{0.8f, 0.6f, {0.4f, 0.6f, 0.5f}, true};
    const auto adjusted = referenceGrade(display, scene, 2.f, {1, 1}, combine, aces).at(0);
    CHECK(std::abs(adjusted[0] - neutral[0]) > 0.01f);
    for (const float channel : adjusted)
        CHECK(std::isfinite(channel));
    CHECK(referenceGrade(display, scene, 2.f, {2, 1}, combine, {}).empty());
}

TEST(LevelPostBloom, GradeGuardsNegativeAcesSumBeforeContrastBoost)
{
    const std::array<Pixel, 4> scene{};
    const std::array<Pixel, 1> combine{};
    const ColorGrade aces{1.f, 1.f, {0.f, 0.5f, 0.5f}, true};
    CHECK(gradeLmt({}, aces)[2] < 0.f);
    const auto shaded = referenceGrade({2, 2}, scene, 1.f, {1, 1}, combine, aces).at(0);
    CHECK(shaded[0] > 0.f);
    CHECK_EQ(shaded[2], 0.f);
}

TEST(LevelPostBloom, ImageCorrectionsMatchOGSRAndGAAfterDisplayEncoding)
{
    const ImageCorrections ogsr{1.f, 1.f, 1.f, {0.5f, 0.5f, 0.5f}};
    const ImageCorrections ga{1.f, 1.f, 1.3f, {0.5f, 0.515f, 0.5f}};
    const std::array<Pixel, 1> scene{{{0.25f, 0.04f, 1.5f, 0.75f}}};
    const std::array<Pixel, 1> combine{{{0.5f, 0.25f, 0.125f, 1.f}}};

    // R4 correction equations evaluated on the native mapped display RGB.
    // Empty combine models disabled bloom or a skipped combine consume.
    const auto ogsrPixel = referenceGrade({1, 1}, scene, 2.f, {}, {}, {}, ogsr).at(0);
    CHECK_NEAR(ogsrPixel[0], 0.60003127f, 2e-6);
    CHECK_NEAR(ogsrPixel[1], 0.30830280f, 2e-6);
    CHECK_NEAR(ogsrPixel[2], 0.85187401f, 2e-6);
    CHECK_EQ(ogsrPixel[3], 0.75f);

    const auto gaWithoutBloom = referenceGrade({1, 1}, scene, 2.f, {}, {}, {}, ga).at(0);
    CHECK_NEAR(gaWithoutBloom[0], 0.65703273f, 2e-6);
    CHECK_NEAR(gaWithoutBloom[1], 0.27876665f, 2e-6);
    CHECK_NEAR(gaWithoutBloom[2], 0.98442829f, 2e-6);

    const auto gaPixel = referenceGrade({1, 1}, scene, 2.f, {1, 1}, combine, {}, ga).at(0);
    CHECK_NEAR(gaPixel[0], 0.76703187f, 2e-6);
    CHECK_NEAR(gaPixel[1], 0.39843215f, 2e-6);
    CHECK_NEAR(gaPixel[2], 0.95636477f, 2e-6);
    CHECK_EQ(gaPixel[3], 0.75f);
}

TEST(LevelPostBloom, ImageCorrectionsHandleBlackWhiteSaturationAndGamma)
{
    const ImageCorrections ogsr{};
    const std::array<float, 3> black{};
    const std::array<float, 3> white{1.f, 1.f, 1.f};
    CHECK(correctDisplayRgb(black, ogsr) == black);
    const auto correctedWhite = correctDisplayRgb(white, ogsr);
    for (const float channel : correctedWhite)
        CHECK_NEAR(channel, 1.f, 1e-6);

    const ImageCorrections monochrome{1.5f, 2.f, 0.f, {}};
    const auto gray = correctDisplayRgb({0.2f, 0.4f, 1.f}, monochrome);
    for (const float channel : gray)
        CHECK_NEAR(channel, 0.77533219f, 1e-6);

    const ImageCorrections oversaturated{1.f, 0.5f, 1.3f, {}};
    const std::array<float, 3> red{1.f, 0.f, 0.f};
    CHECK(correctDisplayRgb(red, oversaturated) == red);
}

TEST(LevelPostBloom, InvalidImageCorrectionsLeaveBloomConsumptionIntact)
{
    const std::array<Pixel, 1> scene{{{0.25f, 0.04f, 1.5f, 1.f}}};
    const std::array<Pixel, 1> combine{{{0.5f, 0.25f, 0.125f, 1.f}}};
    const auto withBloom = referenceGrade({1, 1}, scene, 1.f, {1, 1}, combine, {});
    for (const float gamma : {0.f, -1.f, std::numeric_limits<float>::denorm_min(),
             std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
    {
        ImageCorrections invalid{};
        invalid.gamma = gamma;
        CHECK(!valid(invalid));
        CHECK(referenceGrade({1, 1}, scene, 1.f, {1, 1}, combine, {}, invalid) == withBloom);
    }

    ImageCorrections invalid{};
    invalid.color[1] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!valid(invalid));
    CHECK(referenceGrade({1, 1}, scene, 1.f, {1, 1}, combine, {}, invalid) == withBloom);
}

TEST(LevelPostBloom, CombineSkipsOnlyPairedMaskAndRejectsMissingSettings)
{
    Settings settings{SettingsSource::console, 2.f, 4.f, 0.5f};
    settings.screenRes = {2, 2};
    const std::array<Pixel, 1> up2{};
    settings.maskEnabled = true;
    CHECK(!referenceCombine({1, 1}, settings, up2).empty());
    settings.maskControl = true;
    const char* skip = combineSkipReason(settings);
    CHECK(skip && std::string_view(skip) == "mask_dirt_unsupported");
    CHECK(referenceCombine({1, 1}, settings, up2).empty());
    settings.maskEnabled = false;
    CHECK(!referenceCombine({1, 1}, settings, up2).empty());
    CHECK(referenceCombine({1, 1}, settings, {}).empty());

    auto invalid = settings;
    invalid.source = SettingsSource::missingEnvironment;
    CHECK(referenceCombine({1, 1}, invalid, up2).empty());
    invalid = settings;
    invalid.vibrance = std::numeric_limits<float>::quiet_NaN();
    CHECK(referenceCombine({1, 1}, invalid, up2).empty());
    invalid = settings;
    invalid.exposure = std::numeric_limits<float>::infinity();
    CHECK(referenceCombine({1, 1}, invalid, up2).empty());
    settings.screenRes = {1, 2};
    CHECK(referenceCombine({1, 1}, settings, up2).empty());
}
}

// B1: ssfx_use_aces off. Neutral CDL leaves R4's Reinhard with white 11.2 and a 2.2 encode.
TEST(LevelPostBloom, AcesOffCurveIsR4sPlainBranch)
{
    level_post_bloom::ColorGrade grade{};
    grade.exposure = 1.f;
    grade.saturation = 1.f;
    grade.color = {0.5f, 0.5f, 0.5f};
    for (float x : {0.02f, 0.18f, 1.f, 4.f, 11.2f, 40.f})
    {
        const float expected = (std::min)(1.f, std::pow(x / (x + 1.f) * 12.2f / 11.2f, 1.f / 2.2f));
        for (float channel : level_post_bloom::plainDisplay({x, x, x}, grade))
            CHECK(std::fabs(channel - expected) < 2e-3f);
    }
    CHECK(level_post_bloom::plainDisplay({-1.f, 0.f, 0.f}, grade)[0] < 1e-3f);
    CHECK(level_post_bloom::displayCurveExposure(grade) == -1.f);
    grade.useAces = true;
    CHECK(level_post_bloom::displayCurveExposure(grade) == 1.f);
}
