#pragma once
// phase_pp pass: synthetic fixture and CPU expected values from
// r4_rendertarget_phase_PP.cpp and postprocess.ps.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.
//
// UVs, checked against R4: vertices at 0..size, +.5 in
// stub_notransform_postpr.vs, so pixel i has parameter i/size.
// u_calc_tc_duality_ss starts base0 at (.5 + blur*.5)/size: the pixel centre
// shifted by blur/2 pixels; the duality then moves base1 and the end of base0.
// u_calc_tc_noise: (shift + .5)/tile, plus size/tile (integer division) + 1.
// out = ((lerp(n*noise*2, n, color.a) * color.rgb + brightness) * 2, 1), where
// n = lerp(dot(image, gray.rgb), image, gray.a) and image is the mean of the
// two scene samples, so exchanging base0 and base1 changes nothing and is not a
// planted fault. Colours are D3DCOLOR (ARGB). The noise image has one mip,
// so the fixture does not test the mip level or r__tf_mipbias.
// Tolerance, stated before the first scored run: 1 code of the 8-bit target
// (GPU filter rounding); a planted fault must miss at least 100 pixels.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace phase_pp_fixture
{
constexpr uint32_t kWidth = 128, kHeight = 72, kTileW = 32, kTileH = 16;
constexpr int kCodes = 1;
constexpr uint32_t kMinControlPixels = 100;
constexpr float kBlur = 0.6f, kDualityH = 0.06f, kDualityV = 0.04f;
constexpr uint32_t kColor = 0x40906070u, kGray = 0x80502010u; // alpha: noise and grey amount
constexpr float kBrightness[3]{0.02f, -0.01f, 0.03f};
constexpr uint32_t kShiftX = 5, kShiftY = 3;

struct Uvs
{
    float base0[4], base1[4], noise[4];
};
inline Uvs uvs()
{
    const float w = kWidth, h = kHeight;
    const float u0 = .5f / w + .5f / w * kBlur, v0 = .5f / h + .5f / h * kBlur;
    const float u1 = (w + .5f) / w + .5f / w * kBlur, v1 = (h + .5f) / h + .5f / h * kBlur;
    const float du = kDualityH * .5f, dv = kDualityV * .5f;
    const float nu = (kShiftX + .5f) / kTileW, nv = (kShiftY + .5f) / kTileH;
    return {{u0, v0, u1 - du, v1 - dv}, {u0 + du, v0 + dv, u1, v1},
        {nu, nv, nu + float(kWidth / kTileW) + 1.f, nv + float(kHeight / kTileH) + 1.f}};
}

inline std::vector<uint8_t> scene() // RGBA8
{
    std::vector<uint8_t> out(size_t(kWidth) * kHeight * 4);
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            uint8_t* t = &out[(size_t(y) * kWidth + x) * 4];
            t[0] = uint8_t(20 + x * 3 % 160), t[1] = uint8_t(30 + y * 5 % 150), t[2] = uint8_t(40 + (x + y) * 7 % 120);
            t[3] = 255;
        }
    return out;
}
inline std::vector<uint8_t> noise() // RGBA8
{
    std::vector<uint8_t> out(size_t(kTileW) * kTileH * 4);
    for (uint32_t y = 0; y < kTileH; ++y)
        for (uint32_t x = 0; x < kTileW; ++x)
        {
            uint8_t* t = &out[(size_t(y) * kTileW + x) * 4];
            const uint32_t v = x * 37 + y * 91;
            t[0] = uint8_t(64 + v % 128), t[1] = uint8_t(64 + v * 3 % 128), t[2] = uint8_t(64 + v * 7 % 128);
            t[3] = 255;
        }
    return out;
}

// Linear sample with 8 bits of subtexel precision.
inline std::array<float, 3> sample(const std::vector<uint8_t>& image, int width, int height, float u, float v,
    bool repeat)
{
    const float px = u * width - 0.5f, py = v * height - 0.5f;
    const float x0 = std::floor(px), y0 = std::floor(py);
    const float fx = std::floor((px - x0) * 256.f + 0.5f) / 256.f, fy = std::floor((py - y0) * 256.f + 0.5f) / 256.f;
    std::array<float, 3> out{};
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i)
        {
            int x = int(x0) + i, y = int(y0) + j;
            if (repeat)
                x = (x % width + width) % width, y = (y % height + height) % height;
            else
                x = std::clamp(x, 0, width - 1), y = std::clamp(y, 0, height - 1);
            const float weight = (i ? fx : 1.f - fx) * (j ? fy : 1.f - fy);
            for (int c = 0; c < 3; ++c)
                out[c] += weight * image[(size_t(y) * width + x) * 4 + c] / 255.f;
        }
    return out;
}

inline std::array<float, 4> argb(uint32_t v)
{
    return {((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f, (v >> 24) / 255.f};
}

inline std::vector<uint8_t> expected() // RGBA8
{
    const std::vector<uint8_t> image = scene(), grain = noise();
    const Uvs uv = uvs();
    const auto color = argb(kColor), gray = argb(kGray);
    std::vector<uint8_t> out(size_t(kWidth) * kHeight * 4, 255);
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            const float s = float(x) / kWidth, t = float(y) / kHeight;
            const auto at = [&](const float(&r)[4]) {
                return std::array<float, 2>{r[0] + (r[2] - r[0]) * s, r[1] + (r[3] - r[1]) * t};
            };
            const auto a = at(uv.base0), b = at(uv.base1), n = at(uv.noise);
            const auto right = sample(image, kWidth, kHeight, a[0], a[1], false);
            const auto left = sample(image, kWidth, kHeight, b[0], b[1], false);
            const auto dots = sample(grain, kTileW, kTileH, n[0], n[1], true);
            std::array<float, 3> mean{};
            for (int c = 0; c < 3; ++c)
                mean[c] = (right[c] + left[c]) * .5f;
            const float grey = mean[0] * gray[0] + mean[1] * gray[1] + mean[2] * gray[2];
            for (int c = 0; c < 3; ++c)
            {
                float v = grey + (mean[c] - grey) * gray[3];
                const float noised = v * dots[c] * 2.f;
                v = noised + (v - noised) * color[3];
                v = (v * color[c] + kBrightness[c]) * 2.f;
                out[(size_t(y) * kWidth + x) * 4 + c] = uint8_t(std::floor(std::clamp(v, 0.f, 1.f) * 255.f + .5f));
            }
        }
    return out;
}
}
