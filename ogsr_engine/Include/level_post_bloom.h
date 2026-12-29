#pragma once

#include "level_grade.h"
#include "level_post_blur.h"

#include <string_view>


namespace level_post_bloom
{
using level_post_blur::Extent;
using level_post_blur::Pixel;

enum class SettingsSource { disabled, console, environment, missingEnvironment };

struct ColorGrade
{
    float exposure = 1.f;
    float saturation = 1.f;
    std::array<float, 3> color{0.5f, 0.5f, 0.5f};
    bool useAces = false;
};

inline bool valid(const ColorGrade& grade)
{
    return std::isfinite(grade.exposure) && std::isfinite(grade.saturation) &&
        std::all_of(grade.color.begin(), grade.color.end(),
            [](float channel) { return std::isfinite(channel); });
}

// The CDL exposure as the R4 display map in level_r4_aces_shader.h takes it: the sign
// selects the curve, negative for ssfx_use_aces off. The exposure is positive (0.5..1.5).
// Only for r4MainAcesDisplay/r4AcesLmt constants, not for acesLmt in the legacy grade path.
inline float displayCurveExposure(const ColorGrade& grade)
{
    return grade.useAces ? grade.exposure : -grade.exposure;
}

// R4 pp_img_corrections.xyz and pp_img_cg.xyz for the final display RGB.
struct ImageCorrections
{
    float exposure = 1.f;
    float gamma = 1.f;
    float saturation = 1.f;
    std::array<float, 3> color{0.5f, 0.5f, 0.5f};
};

inline bool valid(const ImageCorrections& settings)
{
    return std::isfinite(settings.exposure) && std::isfinite(settings.saturation) &&
        std::isfinite(settings.gamma) && settings.gamma > 0.f && std::isfinite(1.f / settings.gamma) &&
        std::all_of(settings.color.begin(), settings.color.end(),
            [](float channel) { return std::isfinite(channel); });
}

struct Settings
{
    SettingsSource source = SettingsSource::disabled;
    float threshold = 0.f;
    float exposure = 0.f; // R4 binds this word for the combine; build ignores it.
    float skyIntensity = 0.f;
    float downsampleRadius = 0.f; // Live ps_ssfx_bloom_2.x, shared by downsample and upsample.
    float vibrance = 0.f;
    Extent screenRes{}; // R4 post-AA screen_res.xy, in display pixels.
    bool maskEnabled = false;
    bool maskControl = false;
    ColorGrade grade{};
};

enum class ResponseMode { linear, mapAfterBlur, mapBeforeBlur };

struct BuildResponse
{
    ResponseMode mode = ResponseMode::linear;
    float exposureScale = 1.f;

    constexpr bool mapsInBuild() const { return mode == ResponseMode::mapAfterBlur; }
};

inline constexpr ResponseMode parseResponseMode(std::wstring_view value, bool liveDefault)
{
    if (value == L"0")
        return ResponseMode::linear;
    if (value == L"1")
        return ResponseMode::mapAfterBlur;
    return value == L"2" || liveDefault ? ResponseMode::mapBeforeBlur : ResponseMode::linear;
}

inline constexpr BuildResponse selectBuildResponse(ResponseMode requested, bool gradeMainAces,
    bool syntheticFixture, float appliedScale)
{
    if (requested != ResponseMode::linear && gradeMainAces && !syntheticFixture)
        return {requested, appliedScale};
    return {};
}

inline constexpr std::size_t buildConstantCount = 12; // Three HLSL cbuffer registers.
inline constexpr std::size_t mapConstantCount = 8; // Two HLSL cbuffer registers.

struct CombineGates
{
    float hudX = 0.f;            // m_hud_params.x
    float fakeScopeRadius = 0.f; // fakescope.y
    int pnvMode = 0;            // pnv_param_1.z with SSFX_BEEFS_NVG
};

inline constexpr const char* consumeSkipReason(const CombineGates& gates, const char* combineSkip)
{
    if (combineSkip)
        return combineSkip;
    if (gates.pnvMode != 0)
        return "nvg";
    if (!(gates.hudX < 1.f || gates.fakeScopeRadius <= 0.f))
        return "fake_scope";
    return nullptr;
}

inline bool valid(const Settings& settings)
{
    return (settings.source == SettingsSource::console || settings.source == SettingsSource::environment) &&
        std::isfinite(settings.threshold) && settings.threshold > 0.f &&
        std::isfinite(settings.skyIntensity);
}

inline constexpr float skyEpsilon = 0.001f; // R4 common_functions.h SKY_EPS, in view-space Z.

inline constexpr Extent buildExtent(Extent display)
{
    return {display.width / 2, display.height / 2};
}

inline constexpr bool maskActive(const Settings& settings)
{
    return settings.maskEnabled && settings.maskControl;
}

inline const char* combineSkipReason(const Settings& settings)
{
    if (settings.source == SettingsSource::disabled)
        return "disabled";
    if (settings.source == SettingsSource::missingEnvironment)
        return "missing_environment";
    if (maskActive(settings))
        return "mask_dirt_unsupported";
    if (!std::isfinite(settings.exposure) || !std::isfinite(settings.vibrance) ||
        !valid(settings.grade))
        return "invalid_combine_settings";
    if (!buildExtent(settings.screenRes).pixelCount())
        return "combine_extent";
    return nullptr;
}

inline constexpr std::array<std::uint32_t, 6> downsampleDivisors{2, 4, 8, 16, 32, 64};

struct DownsamplePass
{
    Extent sourceExtent;
    Extent destinationExtent;
    std::array<float, 4> blurSetup;
};

using DownsamplePasses = std::array<DownsamplePass, downsampleDivisors.size()>;

inline constexpr bool supportsDownsampleExtent(Extent display)
{
    return display.width >= downsampleDivisors.back() && display.height >= downsampleDivisors.back();
}

inline std::optional<DownsamplePasses> makeDownsamplePasses(Extent display, float radius)
{
    if (!supportsDownsampleExtent(display) || !std::isfinite(radius))
        return std::nullopt;

    DownsamplePasses passes{};
    Extent source = buildExtent(display);
    for (std::size_t i = 0; i < passes.size(); ++i)
    {
        const auto divisor = downsampleDivisors[i];
        const Extent destination{display.width / divisor, display.height / divisor};
        // RenderScreenTriangle in R4 overrides the viewport with destinationExtent.
        // blur_setup still carries the original fractional divisions.
        passes[i] = {source, destination, {static_cast<float>(display.width) / divisor,
            static_cast<float>(display.height) / divisor, 0.f, radius}};
        source = destination;
    }
    return passes;
}

inline constexpr std::array<std::uint32_t, 5> upsampleDivisors{32, 16, 8, 4, 2};

struct UpsamplePass
{
    std::size_t downsampleIndex;
    Extent downsampleExtent;
    Extent bloomExtent;
    Extent destinationExtent;
    std::array<float, 4> blurSetup;
};

using UpsamplePasses = std::array<UpsamplePass, upsampleDivisors.size()>;

inline std::optional<UpsamplePasses> makeUpsamplePasses(Extent display, float radius)
{
    if (!supportsDownsampleExtent(display) || !std::isfinite(radius))
        return std::nullopt;

    UpsamplePasses passes{};
    const auto seedScale = downsampleDivisors.back();
    Extent bloom{display.width / seedScale, display.height / seedScale};
    for (std::size_t i = 0; i < passes.size(); ++i)
    {
        const auto scale = upsampleDivisors[i];
        const Extent destination{display.width / scale, display.height / scale};
        // Element zero binds down64 twice. Each later element uses the
        // previous upsample for s_bloom and the downsample at that source scale.
        const auto downsampleIndex = downsampleDivisors.size() - 1 - i;
        passes[i] = {downsampleIndex, bloom, bloom, destination,
            {static_cast<float>(display.width) / scale, static_cast<float>(display.height) / scale, 0.f, radius}};
        bloom = destination;
    }
    return passes;
}

namespace detail
{
inline constexpr std::array<float, 3> luminance{0.2125f, 0.7154f, 0.0721f};

inline float unchartedCurve(float x)
{
    constexpr float A = 0.15f, B = 0.50f, C = 0.10f, D = 0.20f, E = 0.02f, F = 0.30f;
    return (x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F) - E / F;
}

inline Pixel sampleLinearClamp(Extent src, std::span<const Pixel> source, float u, float v)
{
    const float x = std::clamp(u * static_cast<float>(src.width) - 0.5f, 0.f, static_cast<float>(src.width - 1));
    const float y = std::clamp(v * static_cast<float>(src.height) - 0.5f, 0.f, static_cast<float>(src.height - 1));
    const auto x0 = static_cast<std::uint32_t>(x);
    const auto y0 = static_cast<std::uint32_t>(y);
    const auto x1 = std::min(x0 + 1, src.width - 1);
    const auto y1 = std::min(y0 + 1, src.height - 1);
    const auto& tl = source[std::size_t{y0} * src.width + x0];
    const auto& tr = source[std::size_t{y0} * src.width + x1];
    const auto& bl = source[std::size_t{y1} * src.width + x0];
    const auto& br = source[std::size_t{y1} * src.width + x1];
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);
    Pixel pixel{};
    for (std::size_t c = 0; c < pixel.size(); ++c)
        pixel[c] = std::lerp(std::lerp(tl[c], tr[c], tx), std::lerp(bl[c], br[c], tx), ty);
    return pixel;
}
} // namespace detail

inline float contrast(float channel, float exponent)
{
    constexpr float mid = 0.18f;
    return std::pow(std::max(0.f, channel), exponent) * mid / std::pow(mid, exponent);
}

inline std::array<float, 3> gradeLmt(std::array<float, 3> rgb, const ColorGrade& grade)
{
    constexpr float blackOffset = 0.00001525878f;
    if (grade.useAces)
    {
        // AP0 -> AP1 before the ACEScc CDL.
        const auto [r, g, b] = rgb;
        rgb = {1.4514393161f * r - 0.2365107469f * g - 0.2149285693f * b,
            -0.0765537734f * r + 1.1762296998f * g - 0.0996759264f * b,
            0.0083161484f * r - 0.0060324498f * g + 0.9977163014f * b};
    }
    float luma = 0.f;
    for (std::size_t c = 0; c < rgb.size(); ++c)
    {
        const float logInput = rgb[c] < 0.00003051757f ? blackOffset + rgb[c] * 0.5f : rgb[c];
        const float logColor = (std::log2(logInput > 0.f ? logInput : blackOffset) + 9.72f) / 17.52f;
        const float scaled = logColor * grade.exposure;
        const float sign = scaled >= 0.f ? 1.f : -1.f;
        rgb[c] = sign * std::pow(std::abs(scaled), 2.f * (1.f - grade.color[c]));
        luma += rgb[c] * detail::luminance[c];
    }
    for (auto& channel : rgb)
    {
        const float logColor = luma + grade.saturation * (channel - luma);
        const float linear = std::exp2(logColor * 17.52f - 9.72f);
        const float decoded = logColor < -0.3013698630f ? 2.f * (linear - blackOffset) : linear;
        channel = contrast(decoded, 0.7f);
    }
    if (grade.useAces)
    {
        // AP1 -> AP0, then Blue_Fix, using the R4 matrix-vector order.
        const auto [r, g, b] = rgb;
        const float x = 0.6954522414f * r + 0.1406786965f * g + 0.1638690622f * b;
        const float y = 0.0447945634f * r + 0.8596711185f * g + 0.0955343182f * b;
        const float z = -0.0055258826f * r + 0.0040252103f * g + 1.0015006723f * b;
        rgb = {0.9404372683f * x - 0.0183068787f * y + 0.0778696104f * z,
            0.0083786969f * x + 0.8286599939f * y + 0.1629613092f * z,
            0.0005471261f * x - 0.0008833746f * y + 1.0003362486f * z};
    }
    return rgb;
}

// CPU mirror of the shader's ssfx_use_aces-off display map, on exposure-scaled linear colour.
inline std::array<float, 3> plainDisplay(std::array<float, 3> rgb, ColorGrade grade)
{
    grade.useAces = false;
    for (auto& channel : rgb)
        channel = std::max(0.f, channel);
    rgb = gradeLmt(rgb, grade); // CDL and contrast reduction
    for (auto& channel : rgb)
    {
        const float boosted = contrast(channel, 1.42857f);
        channel = std::clamp(std::pow(boosted / (boosted + 1.f) / (11.2f / 12.2f), 1.f / 2.2f), 0.f, 1.f);
    }
    return rgb;
}

// With mask_control.x = 0, the combine's LMT input is uniformly black.
inline std::array<float, 3> gradeBlack(const ColorGrade& grade)
{
    return gradeLmt({}, grade);
}

// CPU equivalent of R4 img_corrections.h. The caller validates settings.
inline std::array<float, 3> correctDisplayRgb(std::array<float, 3> rgb, const ImageCorrections& settings)
{
    const auto saturate = [](float x) { return std::clamp(x, 0.f, 1.f); };
    const auto luminance = [](const std::array<float, 3>& color) {
        return color[0] * detail::luminance[0] + color[1] * detail::luminance[1] + color[2] * detail::luminance[2];
    };
    for (auto& channel : rgb)
        channel *= settings.exposure;
    if (std::any_of(settings.color.begin(), settings.color.end(), [](float channel) { return channel > 0.f; }))
    {
        const float luma = luminance(rgb);
        for (std::size_t c = 0; c < rgb.size(); ++c)
        {
            const float color = std::lerp(settings.color[c] * saturate(luma * 2.f),
                1.f, saturate(luma - 0.5f) * 2.f);
            rgb[c] = saturate(std::lerp(rgb[c], color, saturate(luma * 0.15f)));
        }
    }
    const float luma = luminance(rgb);
    for (auto& channel : rgb)
        channel = std::pow(saturate(std::lerp(channel, luma, 1.f - settings.saturation)), 1.f / settings.gamma);
    return rgb;
}

// Evaluate the native presentation grade on decoded FP16 inputs. An empty
// combine represents a skipped consume. Values precede RGBA8 quantization.
inline std::vector<Pixel> referenceGrade(Extent display, std::span<const Pixel> scene, float exposureScale,
    Extent combineExtent, std::span<const Pixel> combine, const ColorGrade& grade,
    const std::optional<ImageCorrections>& corrections = std::nullopt)
{
    if (!display.pixelCount() || scene.size() != display.pixelCount() ||
        !std::isfinite(exposureScale) || exposureScale <= 0.f ||
        (!combine.empty() && combine.size() != combineExtent.pixelCount()))
        return {};

    const bool applyCorrections = corrections && valid(*corrections);
    std::vector<Pixel> result(scene.begin(), scene.end());
    for (std::uint32_t y = 0; y < display.height; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(display.height);
        for (std::uint32_t x = 0; x < display.width; ++x)
        {
            auto& out = result[std::size_t{y} * display.width + x];
            std::array<float, 3> gradedBloom{};
            if (!combine.empty())
            {
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(display.width);
                const auto bloom = detail::sampleLinearClamp(combineExtent, combine, u, v);
                for (std::size_t c = 0; c < gradedBloom.size(); ++c)
                    gradedBloom[c] = std::pow(std::max(0.f, bloom[c] * bloom[3]), 2.2f);
                gradedBloom = gradeLmt(gradedBloom, grade);
            }
            for (std::size_t c = 0; c < gradedBloom.size(); ++c)
            {
                float linear = out[c] * exposureScale;
                if (!combine.empty())
                    linear = contrast(contrast(linear, 0.7f) + gradedBloom[c], 1.42857f);
                out[c] = level_grade::encodeSrgb(level_grade::displayMap(linear, 1.f));
            }
            if (applyCorrections)
            {
                const auto corrected = correctDisplayRgb({out[0], out[1], out[2]}, *corrections);
                std::copy(corrected.begin(), corrected.end(), out.begin());
            }
        }
    }
    return result;
}

// Evaluate the final side-texture draw from decoded FP16 up2 texels.
inline std::vector<Pixel> referenceCombine(Extent sourceExtent, const Settings& settings,
    std::span<const Pixel> up2)
{
    if (combineSkipReason(settings) || !sourceExtent.pixelCount() || up2.size() != sourceExtent.pixelCount())
        return {};

    const auto dst = buildExtent(settings.screenRes);
    const float screenWidth = static_cast<float>(settings.screenRes.width);
    const float screenHeight = static_cast<float>(settings.screenRes.height);
    const float white = 1.f / detail::unchartedCurve(11.2f);
    const auto gradedBlack = gradeBlack(settings.grade);
    const auto sample = [&](float u, float v) { return detail::sampleLinearClamp(sourceExtent, up2, u, v); };
    std::vector<Pixel> result(dst.pixelCount());
    for (std::uint32_t y = 0; y < dst.height; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(dst.height);
        for (std::uint32_t x = 0; x < dst.width; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(dst.width);
            const auto center = sample(u, v);
            const float red = sample(u + 4.5f / screenWidth, v + 5.3f / screenHeight)[0];
            const float blue = sample(u - 3.2f / screenWidth, v - 4.1f / screenHeight)[2];
            Pixel bloom{red, center[1], blue, center[3]};
            const float emission = 1.f + std::sqrt(std::abs(bloom[3]));
            float luma = 0.f;
            for (std::size_t c = 0; c < 3; ++c)
            {
                const float bright = std::clamp(std::sqrt(std::abs(bloom[c])) * emission, 0.f, 1.f);
                bloom[c] = detail::unchartedCurve(bright * settings.exposure) * white;
                luma += bloom[c] * detail::luminance[c];
            }
            for (std::size_t c = 0; c < 3; ++c)
            {
                const float color = luma + settings.vibrance * (bloom[c] - luma);
                const float linear = std::pow(std::max(0.f, color), 2.2f);
                const float inverseMapped = linear / std::max(0.004f, 1.f - linear);
                const float reduced = std::pow(inverseMapped, 0.7f) * 0.18f / std::pow(0.18f, 0.7f);
                // ACES grading can produce negative channels; fractional pow requires nonnegative input.
                const float boosted = std::pow(std::max(0.f, reduced + gradedBlack[c]), 1.42857f) * 0.18f / std::pow(0.18f, 1.42857f);
                bloom[c] = std::pow(std::max(0.f, boosted / (1.f + boosted)), 0.45454545f);
            }
            bloom[3] = 1.f;
            result[std::size_t{y} * dst.width + x] = bloom;
        }
    }
    return result;
}

// Evaluate one draw from makeDownsamplePasses in float precision. Feeding
// decoded readbacks includes the previous draw's FP16 rounding. GPU sampler
// precision and destination rounding still apply to the current draw.
inline std::vector<Pixel> referenceDownsample(const DownsamplePass& pass, std::span<const Pixel> source)
{
    const auto src = pass.sourceExtent;
    const auto dst = pass.destinationExtent;
    if (!src.pixelCount() || !dst.pixelCount() || source.size() != src.pixelCount())
        return {};

    const auto sample = [&](float u, float v) { return detail::sampleLinearClamp(src, source, u, v); };
    const float du = ((1.f / pass.blurSetup[0]) * 0.5f) * pass.blurSetup[3];
    const float dv = ((1.f / pass.blurSetup[1]) * 0.5f) * pass.blurSetup[3];
    std::vector<Pixel> result(dst.pixelCount());
    for (std::uint32_t y = 0; y < dst.height; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(dst.height);
        for (std::uint32_t x = 0; x < dst.width; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(dst.width);
            const auto center = sample(u, v);
            const auto bl = sample(u - du, v + dv);
            const auto br = sample(u + du, v + dv);
            const auto tr = sample(u + du, v - dv);
            const auto tl = sample(u - du, v - dv);
            auto& out = result[std::size_t{y} * dst.width + x];
            for (std::size_t c = 0; c < out.size(); ++c)
                out[c] = (4.f * center[c] + bl[c] + br[c] + tr[c] + tl[c]) * 0.125f;
        }
    }
    return result;
}

// Evaluate one draw on decoded inputs before GPU sampling and FP16 rounding.
inline std::vector<Pixel> referenceUpsample(const UpsamplePass& pass,
    std::span<const Pixel> bloom, std::span<const Pixel> downsample)
{
    const auto dst = pass.destinationExtent;
    if (!dst.pixelCount() || !pass.bloomExtent.pixelCount() || !pass.downsampleExtent.pixelCount() ||
        bloom.size() != pass.bloomExtent.pixelCount() || downsample.size() != pass.downsampleExtent.pixelCount())
        return {};

    const float du = (1.f / pass.blurSetup[0]) * pass.blurSetup[3];
    const float dv = (1.f / pass.blurSetup[1]) * pass.blurSetup[3];
    const std::array<std::array<float, 2>, 9> offsets{{
        {-du, dv}, {0.f, dv}, {du, dv},
        {-du, 0.f}, {0.f, 0.f}, {du, 0.f},
        {-du, -dv}, {0.f, -dv}, {du, -dv},
    }};
    std::vector<Pixel> result(dst.pixelCount());
    for (std::uint32_t y = 0; y < dst.height; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(dst.height);
        for (std::uint32_t x = 0; x < dst.width; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(dst.width);
            auto& out = result[std::size_t{y} * dst.width + x];
            for (const auto& offset : offsets)
            {
                const auto pixel = detail::sampleLinearClamp(pass.bloomExtent, bloom, u + offset[0], v + offset[1]);
                for (std::size_t c = 0; c < out.size(); ++c)
                    out[c] += pixel[c];
            }
            for (const auto tap : {1, 3, 5, 7})
            {
                const auto& offset = offsets[tap];
                const auto pixel = detail::sampleLinearClamp(pass.downsampleExtent, downsample, u + offset[0], v + offset[1]);
                for (std::size_t c = 0; c < out.size(); ++c)
                    out[c] += pixel[c];
            }
            for (auto& channel : out)
                channel = std::clamp(channel / 13.f, 0.f, 1.f);
        }
    }
    return result;
}

inline Pixel buildPixel(const Settings& settings, const Pixel& blur2,
    const Pixel& emissive, float positionZ)
{
    Pixel result{};
    const float multiplier = positionZ <= skyEpsilon ? settings.skyIntensity : 1.f;
    for (std::size_t channel = 0; channel < 3; ++channel)
    {
        const float bright = std::pow(std::abs(blur2[channel] * multiplier), settings.threshold);
        result[channel] = std::clamp(bright + emissive[channel], 0.f, 1.f);
    }
    result[3] = emissive[0] + emissive[1] + emissive[2];
    return result;
}

// CPU evaluator for the build draw. Inputs are decoded from their actual
// textures. R4 Blur2 is post-map RGBA8 UNORM, native Blur2 is linear FP16;
// both use UNORM emissive and point-sampled position.z. The evaluator
// leaves output half rounding and hardware sampler precision to the caller.
inline std::vector<Pixel> referenceBuild(Extent display, Extent render,
    const Settings& settings, std::span<const Pixel> blur2,
    std::span<const Pixel> emissive, std::span<const Pixel> position)
{
    const Extent half = buildExtent(display);
    if (!valid(settings) || !half.pixelCount() || !render.pixelCount() ||
        blur2.size() != half.pixelCount() || emissive.size() != render.pixelCount() ||
        position.size() != render.pixelCount())
        return {};

    struct LinearAxis { std::size_t first, second; float weight; };
    const auto linearAxis = [](float uv, std::uint32_t size) {
        const float texel = uv * static_cast<float>(size) - 0.5f;
        const float base = std::floor(texel);
        const auto first = base < 0.f ? size - 1 : static_cast<std::uint32_t>(base);
        return LinearAxis{first, (first + 1) % size, texel - base};
    };

    std::vector<Pixel> result(half.pixelCount());
    for (std::uint32_t y = 0; y < half.height; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(half.height);
        const auto sy = linearAxis(v, render.height);
        const auto py = static_cast<std::size_t>(v * static_cast<float>(render.height));
        for (std::uint32_t x = 0; x < half.width; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(half.width);
            const auto sx = linearAxis(u, render.width);
            const auto px = static_cast<std::size_t>(u * static_cast<float>(render.width));
            const auto& tl = emissive[sy.first * render.width + sx.first];
            const auto& tr = emissive[sy.first * render.width + sx.second];
            const auto& bl = emissive[sy.second * render.width + sx.first];
            const auto& br = emissive[sy.second * render.width + sx.second];
            Pixel emission{};
            for (std::size_t channel = 0; channel < 3; ++channel)
                emission[channel] = std::lerp(std::lerp(tl[channel], tr[channel], sx.weight),
                    std::lerp(bl[channel], br[channel], sx.weight), sy.weight);

            // Blur2 and the destination share an extent, so the linear
            // scene fetch is at the corresponding texel center.
            const auto index = std::size_t{y} * half.width + x;
            result[index] = buildPixel(settings, blur2[index], emission,
                position[py * render.width + px][2]);
        }
    }
    return result;
}
} // namespace level_post_bloom
