#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Ordinary main-view SSFX_Blur producer. The SSFX_BEEFS_NVG lens-mask branches
// of ogsr_blur.ps use different filters and are outside this reference.
namespace level_post_blur
{
struct Extent
{
    std::uint32_t width;
    std::uint32_t height;

    constexpr std::size_t pixelCount() const { return std::size_t{width} * height; }
};

enum class Image
{
    postLensMain,
    blurH2, blur2,
    blurH4, blur4,
    blurH8, blur8,
};

struct Pass
{
    Image source;
    Image destination;
    Extent sourceExtent;
    Extent destinationExtent;
    std::array<float, 4> r4Params;
};

using Passes = std::array<Pass, 6>;

// Isolated GPU fixture shared with the CPU reference test.
inline constexpr Extent traceExtent{32, 24};
inline constexpr std::uint32_t traceX = 15;
inline constexpr std::uint32_t traceY = 11;
inline constexpr float traceDim = 1.f;
inline constexpr float traceBright = 32.f;

// Array order is the ogsr_blur.s element order. Each pair starts from the same
// read-only, display-sized postprocess0. R4 uses integer extents and passes
// the fractional scaled dimensions in blur_params.zw.
inline constexpr std::optional<Passes> makePasses(Extent display, bool renderingPip)
{
    // PiP combine returns before phase_blur. Below 8x8 the complete R4
    // producer has a zero-sized target and cannot be scheduled.
    if (renderingPip || display.width < 8 || display.height < 8)
        return std::nullopt;

    constexpr std::array<std::uint32_t, 3> divisors{2, 4, 8};
    constexpr std::array<Image, 3> intermediate{Image::blurH2, Image::blurH4, Image::blurH8};
    constexpr std::array<Image, 3> output{Image::blur2, Image::blur4, Image::blur8};
    Passes passes{};
    for (std::size_t i = 0; i < divisors.size(); ++i)
    {
        const auto divisor = divisors[i];
        const Extent reduced{display.width / divisor, display.height / divisor};
        const float width = static_cast<float>(display.width) / static_cast<float>(divisor);
        const float height = static_cast<float>(display.height) / static_cast<float>(divisor);
        passes[2 * i] = {Image::postLensMain, intermediate[i], display, reduced, {1.f, 0.f, width, height}};
        passes[2 * i + 1] = {intermediate[i], output[i], reduced, reduced, {0.f, 1.f, width, height}};
    }
    return passes;
}

using Offset = std::array<float, 2>;
using Pixel = std::array<float, 4>;
inline constexpr std::size_t tapCount = 16;
inline constexpr float tapWeight = 1.f / static_cast<float>(tapCount);

// SSFX_Blur rotates a radius-scaled (1, 1) row vector before each fetch.
// These factors exclude the per-pixel radius and the display texel size.
inline constexpr auto tapOffsets = []
{
    std::array<Offset, tapCount> offsets{};
    float x = 1.f;
    float y = 1.f;
    float r = 0.9f;
    for (auto& offset : offsets)
    {
        r += 1.f / r;
        const float rotatedX = x * -0.666276f - y * 0.745705f;
        y = x * 0.745705f + y * -0.666276f;
        x = rotatedX;
        offset = {x * (r - 1.f), y * (r - 1.f)};
    }
    return offsets;
}();

inline Offset tapScale(float u, float v, Extent display)
{
    const auto frac = [](float x) { return x - std::floor(x); };
    const float width = static_cast<float>(display.width);
    const float height = static_cast<float>(display.height);
    const float noiseInput = 0.06711056f * frac(u * 0.5f * width) + 0.00583715f * frac(v * 0.5f * height);
    const float radius = 0.25f * frac(52.9829189f * frac(noiseInput)) * 6.28f;
    return {radius / width, radius / height};
}

enum class TargetFormat
{
    rgba8Unorm,  // R4 writes quantized UNORM at both draws of every pair.
    rgba16Float, // Native uses FP16 targets. CPU oracle keeps float precision without [0, 1] saturation.
};

namespace detail
{
// smp_rtlinear at mip 0. UVs address texel centers at (i + 0.5) / size.
// Clamping in texel space replicates edge texels independently on each axis.
inline Pixel sampleLinearClamp(std::span<const Pixel> source, Extent extent, float u, float v)
{
    const float x = std::clamp(u * static_cast<float>(extent.width) - 0.5f, 0.f, static_cast<float>(extent.width - 1));
    const float y = std::clamp(v * static_cast<float>(extent.height) - 0.5f, 0.f, static_cast<float>(extent.height - 1));
    const auto x0 = static_cast<std::uint32_t>(x);
    const auto y0 = static_cast<std::uint32_t>(y);
    const auto x1 = x0 + (x0 < extent.width - 1 ? 1u : 0u);
    const auto y1 = y0 + (y0 < extent.height - 1 ? 1u : 0u);
    const float tx = x - static_cast<float>(x0);
    const float ty = y - static_cast<float>(y0);
    const Pixel& topLeft = source[std::size_t{y0} * extent.width + x0];
    const Pixel& topRight = source[std::size_t{y0} * extent.width + x1];
    const Pixel& bottomLeft = source[std::size_t{y1} * extent.width + x0];
    const Pixel& bottomRight = source[std::size_t{y1} * extent.width + x1];
    Pixel rgb{};
    for (std::size_t c = 0; c < 3; ++c)
    {
        const float top = std::lerp(topLeft[c], topRight[c], tx);
        const float bottom = std::lerp(bottomLeft[c], bottomRight[c], tx);
        rgb[c] = std::lerp(top, bottom, ty);
    }
    return rgb;
}
} // namespace detail

// Evaluate one draw from makePasses. The caller routes its result to the next
// draw via the image bindings. Source is a tightly packed RGBA image with
// finite channels. The FP16 oracle omits half rounding and hardware sampler
// precision. R4 models conversion after filtering, including on the final draw.
inline std::vector<Pixel> referencePass(const Pass& pass, Extent display, std::span<const Pixel> source, TargetFormat target)
{
    const Extent src = pass.sourceExtent;
    const Extent dst = pass.destinationExtent;
    if (source.size() != src.pixelCount() || src.pixelCount() == 0 || dst.pixelCount() == 0 ||
        display.width == 0 || display.height == 0)
        return {};

    std::vector<Pixel> result(dst.pixelCount());
    for (std::uint32_t y = 0; y < dst.height; ++y)
    {
        for (std::uint32_t x = 0; x < dst.width; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(dst.width);
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(dst.height);
            const auto scale = tapScale(u, v, display);
            Pixel output{};
            for (const auto& offset : tapOffsets)
            {
                const auto sample = detail::sampleLinearClamp(source, src, u + offset[0] * scale[0], v + offset[1] * scale[1]);
                for (std::size_t c = 0; c < 3; ++c)
                    output[c] += sample[c];
            }

            for (std::size_t c = 0; c < 3; ++c)
            {
                output[c] *= tapWeight;
                if (target == TargetFormat::rgba8Unorm)
                    output[c] = std::round(std::clamp(output[c], 0.f, 1.f) * 255.f) / 255.f;
            }
            output[3] = 1.f;
            result[std::size_t{y} * dst.width + x] = output;
        }
    }
    return result;
}
} // namespace level_post_blur
