#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace level_post_shafts
{
struct Extent
{
    std::uint32_t width = 0, height = 0;
};

enum class Decision { unavailable, heatvision, disabled, otherMode, ogse, manowar };

constexpr Decision r4Decision(bool heatvision, bool enabled, bool ogseMode, bool manowarMode = false)
{
    if (heatvision)
        return Decision::heatvision;
    if (!enabled)
        return Decision::disabled;
    return ogseMode ? Decision::ogse : manowarMode ? Decision::manowar : Decision::otherMode;
}

constexpr const char* decisionName(Decision decision)
{
    switch (decision)
    {
    case Decision::heatvision: return "heatvision";
    case Decision::disabled: return "disabled";
    case Decision::otherMode: return "other_mode";
    case Decision::ogse: return "ogse";
    case Decision::manowar: return "manowar";
    default: return "unavailable";
    }
}

struct BlurInputs
{
    // Shader rows of m_VP, as uploaded by R4's Fmatrix constant setter.
    std::array<float, 16> viewProjection{};
    std::array<float, 4> eyePosition{}, eyeDirection{}, sunDirection{};
    float intensity = 0.f, length = 0.f, radius = 0.f;
};

enum class JitterHq { unavailable, nullSrv, bound };

constexpr const char* jitterHqName(JitterHq jitter)
{
    switch (jitter)
    {
    case JitterHq::nullSrv: return "null";
    case JitterHq::bound: return "bound";
    default: return "unavailable";
    }
}

struct FinalInputs
{
    std::array<float, 4> sunColor{};
    JitterHq jitterHq = JitterHq::unavailable;
};

// ss_manowar (r_SunShafts_Radius and _Blend, the two sample steps, the weather's raw intensity).
struct ManowarInputs
{
    float radius = 0.f, blend = 0.f, step0 = 0.f, step1 = 0.f, sunShaftsIntensity = 0.f;
};

// R4 accum_direct_volumetric (the volumetric sun). Claude Sonnet 5.6 (W1).
struct VolumetricInputs
{
    bool selected = false; // the mode has the volumetric sun: the target exists from now on
    bool draw = false;
    std::uint32_t quality = 0; // r_sun_shafts 1..3: 15, 25 or 30 ray samples
    float intensity = 0.f;     // the weather's sun shafts intensity
    std::array<float, 3> sunColor{};
    std::array<float, 3> sunDirection{}; // view space, normalized
    float fogNear = 0.f, fogFar = 0.f;
};

// A byte of a SNORM texture, as the sampler reads it (R4's jitter0).
constexpr float snormByte(std::uint8_t byte)
{
    const int value = byte > 127 ? static_cast<int>(byte) - 256 : static_cast<int>(byte);
    return value <= -127 ? -1.f : static_cast<float>(value) / 127.f;
}

// r4_rendertarget_accum_direct.cpp:10-35, the far cascade's volume: the corners of the middle
// cascade's clip box from z 0.7 to 1, and the twelve triangles of R4's index list.
constexpr float kVolumeCorners[8][3] = {{-1, -1, 0.7f}, {-1, -1, 1}, {-1, 1, 1}, {-1, 1, 0.7f},
    {1, 1, 1}, {1, 1, 0.7f}, {1, -1, 1}, {1, -1, 0.7f}};
constexpr std::uint32_t kVolumeIndices[36] = {3, 2, 1, 3, 1, 0, 7, 6, 5, 5, 6, 4, 3, 5, 2, 4, 2, 5,
    1, 6, 7, 7, 0, 1, 5, 3, 0, 7, 5, 0, 1, 4, 6, 2, 4, 1};

// The corners in view space, from the receiver's view-to-clip matrix of the middle cascade
// (row vectors, affine). False when that matrix cannot be inverted.
inline bool volumeCorners(const float (&volume)[16], float (&out)[8][4])
{
    const float a = volume[0], b = volume[1], c = volume[2], d = volume[4], e = volume[5],
        f = volume[6], g = volume[8], h = volume[9], i = volume[10];
    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (!(det != 0.f) || !(det - det == 0.f))
        return false;
    const float r = 1.f / det;
    const float inverse[3][3] = {{(e * i - f * h) * r, (c * h - b * i) * r, (b * f - c * e) * r},
        {(f * g - d * i) * r, (a * i - c * g) * r, (c * d - a * f) * r},
        {(d * h - e * g) * r, (b * g - a * h) * r, (a * e - b * d) * r}};
    for (std::size_t corner = 0; corner < 8; ++corner)
    {
        const float x = kVolumeCorners[corner][0] - volume[12];
        const float y = kVolumeCorners[corner][1] - volume[13];
        const float z = kVolumeCorners[corner][2] - volume[14];
        for (std::size_t axis = 0; axis < 3; ++axis)
            out[corner][axis] = x * inverse[0][axis] + y * inverse[1][axis] + z * inverse[2][axis];
        out[corner][3] = 1.f;
    }
    return true;
}

struct Inputs
{
    Extent display{};
    Decision decision = Decision::unavailable;
    BlurInputs blur{};
    FinalInputs final{};
    ManowarInputs manowar{};
    bool manowarSelected = false; // the mode is ss_manowar: its targets and pipelines exist from now on
    VolumetricInputs volumetric{};
};

constexpr std::array<float, 4> renderRes(Extent render)
{
    const auto width = static_cast<float>(render.width);
    const auto height = static_cast<float>(render.height);
    return {width, height, 1.f / width, 1.f / height};
}

// CPU reference for the display-space triangle UV and render-space Load taps.
constexpr std::array<std::array<int, 2>, 3> taps(
    std::uint32_t x, std::uint32_t y, Extent display, Extent render)
{
    const auto [width, height, invWidth, invHeight] = renderRes(render);
    const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(display.width);
    const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(display.height);
    return {{
        {static_cast<int>(u * width), static_cast<int>((v + invHeight) * height)},
        {static_cast<int>((u + invWidth) * width), static_cast<int>((v + 0.65f * invHeight) * height)},
        {static_cast<int>((u - invWidth) * width), static_cast<int>((v + 0.65f * invHeight) * height)},
    }};
}

struct Mask
{
    float rgb, alpha;
};

// The input is view-space Z from Position.z. Texture.Load returns zero for
// out-of-range taps, matching the cleared sky value.
constexpr Mask mask(float first, float second, float third)
{
    const auto normalized = [](float depth) {
        return depth >= 0.001f ? std::clamp(depth / 180.f, 0.f, 1.f) : 0.f;
    };
    const float alpha = (normalized(first) + normalized(second) + normalized(third)) * 0.333f;
    return {std::clamp(1.f - alpha * 1000.f, 0.f, 1.f), alpha};
}

inline constexpr std::array blurSteps{1.f, 0.7f, 0.3f};
inline constexpr float blurLength = 0.2f;
inline constexpr int blurSamples = 11; // 55 * blurLength

constexpr std::array<float, 4> blurParams(const BlurInputs& inputs, std::size_t pass)
{
    return {inputs.intensity, inputs.length, blurSteps[pass], inputs.radius};
}

struct ProjectedSun
{
    float u, v, angleCos;
};

// CPU reference for the shader projection, also used in the trace receipt.
inline ProjectedSun projectSun(const BlurInputs& inputs)
{
    const auto& d = inputs.sunDirection;
    const auto& m = inputs.viewProjection;
    const auto& eye = inputs.eyePosition;
    const auto& forward = inputs.eyeDirection;
    const float distance = 180.f / std::sqrt(1.f - d[1] * d[1]);
    const float x = distance * d[0] + eye[0];
    const float y = distance * d[1] + eye[1];
    const float z = distance * d[2] + eye[2];
    const float clipX = x * m[0] + y * m[1] + z * m[2] + m[3];
    const float clipY = x * m[4] + y * m[5] + z * m[6] + m[7];
    const float clipW = x * m[12] + y * m[13] + z * m[14] + m[15];
    const float invLength = 1.f / std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    const float angle = -forward[0] * (d[0] * invLength) -
        forward[1] * (d[1] * invLength) - forward[2] * (d[2] * invLength);
    return {(clipX + clipW) * 0.5f / clipW, (clipW - clipY) * 0.5f / clipW, angle};
}

// CPU reference for the two off-center E4 taps. The swizzle is R4's yx.
inline std::array<float, 2> finalTapOffset(float u, float v, ProjectedSun sun, Extent display)
{
    const float du = sun.u - u;
    const float dv = sun.v - v;
    const float length = std::sqrt(du * du + dv * dv);
    if (length == 0.f)
        return {};
    return {dv / length / static_cast<float>(display.width),
        du / length / static_cast<float>(display.height)};
}

// CPU reference for the measured null-HQ case. Samples are already linearly filtered.
constexpr std::array<float, 4> finalPixel(const std::array<float, 3>& scene,
    const std::array<float, 3>& center, const std::array<float, 3>& plus,
    const std::array<float, 3>& minus, const std::array<float, 4>& sunColor, float intensity)
{
    std::array<float, 4> result{0.f, 0.f, 0.f, 1.f};
    for (std::size_t c = 0; c < scene.size(); ++c)
    {
        const float shafts = center[c] * 0.5f + plus[c] * 0.25f + minus[c] * 0.25f;
        result[c] = scene[c] + shafts * sunColor[c] * (1.f - scene[c]) * intensity;
    }
    return result;
}

inline float unorm8(float value)
{
    // D3D UNORM saturates (including NaN to zero) and rounds ties to even.
    const float scaled = (std::max)(0.f, (std::min)(value, 1.f)) * 255.f;
    const int lower = static_cast<int>(scaled);
    const float fraction = scaled - static_cast<float>(lower);
    return static_cast<float>(lower + (fraction > 0.5f || (fraction == 0.5f && lower % 2))) / 255.f;
}

// CPU reference for one pass. read returns normalized RGBA8 values for in-bounds pixels.
template <typename Read>
std::array<float, 4> blurPixel(std::uint32_t x, std::uint32_t y, Extent screen,
    ProjectedSun sun, const std::array<float, 4>& params, Read read)
{
    const auto [width, height, invWidth, invHeight] = renderRes(screen);
    float u = (static_cast<float>(x) + 0.5f) * invWidth;
    float v = (static_cast<float>(y) + 0.5f) * invHeight;
    const float du = sun.u - u;
    const float dv = sun.v - v;
    const float aspectV = dv * (1.333f * height / width);
    const auto saturate = [](float value) { return (std::max)(0.f, (std::min)(value, 1.f)); };
    const float fade = saturate(saturate(sun.angleCos) *
        saturate(1.f - saturate(std::sqrt(du * du + aspectV * aspectV) / params[3])));
    const float step = sun.angleCos * params[2] * params[1] * blurLength;
    const auto load = [&](float tu, float tv) -> std::array<float, 4> {
        const float px = std::trunc(tu * width);
        const float py = std::trunc(tv * height);
        if (!(px >= 0.f && px < width && py >= 0.f && py < height))
            return {};
        return read(static_cast<int>(px), static_cast<int>(py));
    };

    auto accum = load(u, v);
    for (int i = 1; i < blurSamples; ++i)
    {
        u += du * step;
        v += dv * step;
        const auto sample = load(u, v);
        const float weight = 1.f - static_cast<float>(i) / blurSamples;
        for (std::size_t c = 0; c < 3; ++c)
            accum[c] += sample[c] * weight;
    }
    for (std::size_t c = 0; c < 3; ++c)
        accum[c] = unorm8(accum[c] / blurSamples * 2.f * fade);
    accum[3] = unorm8(accum[3] / blurSamples * 2.f +
        (saturate(sun.angleCos * 0.1f + 0.9f) - 0.99999f));
    return accum;
}

// ssss_mrmnwar: CPU reference. The mask keeps only the sky's colour.
constexpr std::array<float, 4> manowarMask(const std::array<float, 3>& scene, float depth)
{
    const float r = std::clamp(depth / 100.f, 0.f, 1.f) * 1000.f;
    return {std::clamp(scene[0] * (1.f - r), 0.f, 1.f), std::clamp(scene[1] * (1.f - r), 0.f, 1.f),
        std::clamp(scene[2] * (1.f - r), 0.f, 1.f), std::clamp(r, 0.f, 1.f)};
}

struct ManowarTerm
{
    std::array<float, 3> light{}, colour{};
};

// ssss_mrmnwar_display.ps: what depends on the rays only.
inline ManowarTerm manowarTerm(std::array<float, 4> shafts, const std::array<float, 3>& sunColor,
    float intensity, float blend, float sunShaftsIntensity)
{
    const float mask = std::clamp(1.00001f - shafts[3], 0.f, 1.f) * blend * 2.f;
    std::array<float, 3> colour{};
    if (sunColor[0] != 0.f && sunColor[1] != 0.f && sunColor[2] != 0.f)
    {
        const float length = std::sqrt(sunColor[0] * sunColor[0] + sunColor[1] * sunColor[1] + sunColor[2] * sunColor[2]);
        for (std::size_t c = 0; c < 3; ++c)
            colour[c] = sunColor[c] / length;
    }
    else
    {
        for (std::size_t c = 0; c < 3; ++c)
        {
            colour[c] = std::pow(sunColor[c], 1.f / 1.5f) * 10.f;
            shafts[c] *= std::clamp(sunShaftsIntensity / (sunShaftsIntensity + 1.f), 0.f, 1.f);
        }
    }
    ManowarTerm term;
    for (std::size_t c = 0; c < 3; ++c)
    {
        term.light[c] = shafts[c] * intensity * colour[c];
        term.colour[c] = colour[c] * mask * 0.5f + 0.5f;
    }
    return term;
}

// The display composite, as the grade pass applies it.
inline std::array<float, 3> manowarComposite(const std::array<float, 3>& display, const ManowarTerm& term)
{
    std::array<float, 3> result{};
    for (std::size_t c = 0; c < 3; ++c)
    {
        const float a = (std::max)(display[c] + term.light[c] * (1.f - display[c]), 0.f);
        const float b = term.colour[c];
        const float soft = b < 0.5f ? 2.f * a * b + a * a * (1.f - 2.f * b)
                                    : std::sqrt(a) * (2.f * b - 1.f) + 2.f * a * (1.f - b);
        result[c] = soft;
    }
    return result;
}
}
