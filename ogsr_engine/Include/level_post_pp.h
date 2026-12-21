#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace level_post_pp
{
inline constexpr char noiseName[] = "fx\\fx_noise2";

using Float2 = std::array<float, 2>;
using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;
using UvRect = Float4;

inline std::uint32_t packedColor(std::uint32_t rgb, float amount)
{
    const int alpha = std::clamp(static_cast<int>(std::floor((1.f - amount) * 255.f)), 0, 255);
    return (rgb & 0x00ffffffu) | (static_cast<std::uint32_t>(alpha) << 24);
}

struct SceneUvs
{
    UvRect right;
    UvRect left;
};

inline SceneUvs sceneUvs(float width, float height, float blur, float dualityH, float dualityV)
{
    const float halfU = .5f / width;
    const float halfV = .5f / height;
    const float u0 = halfU + halfU * blur;
    const float v0 = halfV + halfV * blur;
    const float u1 = (width + .5f) / width + halfU * blur;
    const float v1 = (height + .5f) / height + halfV * blur;
    const float du = dualityH * .5f;
    const float dv = dualityV * .5f;
    return {{u0, v0, u1 - du, v1 - dv}, {u0 + du, v0 + dv, u1, v1}};
}

inline UvRect noiseUvs(std::uint32_t width, std::uint32_t height,
    std::uint32_t tileWidth, std::uint32_t tileHeight,
    std::uint32_t shiftX, std::uint32_t shiftY)
{
    const float u = (static_cast<float>(shiftX) + .5f) / static_cast<float>(tileWidth);
    const float v = (static_cast<float>(shiftY) + .5f) / static_cast<float>(tileHeight);
    return {u, v, u + static_cast<float>(width / tileWidth) + 1.f,
        v + static_cast<float>(height / tileHeight) + 1.f};
}

struct NoiseMip
{
    std::size_t rowPitch;
    std::vector<std::uint8_t> bytes;
};

struct NoiseImage
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t dxgiFormat = 0;
    std::vector<NoiseMip> mips;
};

struct Settings
{
    std::uint32_t color = 0;
    std::uint32_t grayColor = 0;
    Float3 brightness{};
    SceneUvs scene{};
    UvRect noise{};
    Float2 duality{};
    float blur = 0.f;
    float grayAmount = 0.f;
    float noiseAmount = 0.f;
    float noiseScale = 0.f;
    float noiseFps = 0.f;
    float noiseMipBias = 0.f;
    float cmapInfluence = 0.f;
    float cmapInterpolate = 0.f;
    bool cmap = false;
    std::shared_ptr<const NoiseImage> noiseImage;
};

inline const char* skipReason(const Settings& settings)
{
    if (settings.cmap)
        return "unsupported_cmap";
    if (!settings.noiseImage)
        return "missing_fx_noise2";
    return nullptr;
}
} // namespace level_post_pp
