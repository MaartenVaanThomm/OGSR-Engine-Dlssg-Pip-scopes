#pragma once
// Sun shadows end to end: the casters of sun_shadow_fixture.h seen by a flat
// receiver behind them. The cascades drawn by game/sun_shadow are what
// game/local_lights samples; the expectation samples sun_fixture::expect()'s
// CPU depth instead, never a GPU image. Receiver depth and transforms put
// every caster nearer the light than the receiver, so the image is the
// casters' shadows. Scored with both passes' committed tolerance files.
// Standard library, vk_frame.h and level_local.h only, so tests/ can check it.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "local_fixture.h"
#include "sun_shadow_fixture.h"

namespace sun_chain_fixture
{
using local_fixture::V3;

constexpr float kProjectionX = 0.5f, kProjectionY = 0.625f;      // receiver spans +-10 x +-8
constexpr float kSelectHalf[2][2] = {{3.5f, 3.f}, {7.f, 6.f}}; // near, middle; the rest is far
constexpr float kSunColor[4] = {0.9f, 0.8f, 0.6f, 0.4f};
constexpr float kSunDirection[4] = {0.f, 0.f, 1.f, 0.f}; // along the cascades' view

// Receiver matrices over the caster graphs' own transforms.
inline void receive(vk_frame::SunShadows& sun, uint32_t quality)
{
    for (uint32_t c = 0; c < 3; ++c)
    {
        const float* t = sun.cascades[c].transform; // orthographic, centred
        float* s = sun.shadow[c];
        std::fill(s, s + 16, 0.f);
        s[0] = 0.5f * t[0];
        s[5] = -0.5f * t[5];
        s[10] = t[10];
        s[12] = s[13] = 0.5f;
        s[14] = t[14];
        s[15] = 1.f;
        float* v = sun.volume[c];
        std::fill(v, v + 16, 0.f);
        v[0] = 1.f / kSelectHalf[c < 2 ? c : 1][0];
        v[5] = 1.f / kSelectHalf[c < 2 ? c : 1][1];
        v[14] = 0.8f;
        v[15] = 1.f;
    }
    sun.quality = quality;
}

// Quality 0 (one tap) or 1 (eight taps) of N7SunFilter over an expected map.
// scored is cleared when a sampled texel is not.
inline double filter(const sun_fixture::Expected& map, double u, double v, float reference, uint32_t quality,
    bool& scored)
{
    const uint32_t edge = map.edge;
    const auto compare = [&](double cu, double cv) {
        const double x = cu * edge - 0.5, y = cv * edge - 0.5, fx = x - std::floor(x), fy = y - std::floor(y);
        const auto at = [&](double px, double py) {
            const auto clamp = [&](double c) {
                return static_cast<size_t>(std::clamp(static_cast<int>(std::floor(c)), 0, static_cast<int>(edge) - 1));
            };
            const size_t i = clamp(py) * edge + clamp(px);
            scored &= map.scored[i] != 0;
            return reference <= map.code[i] / 16777215.0 ? 1.0 : 0.0;
        };
        return (at(x, y) * (1 - fx) + at(x + 1, y) * fx) * (1 - fy) +
            (at(x, y + 1) * (1 - fx) + at(x + 1, y + 1) * fx) * fy;
    };
    if (!quality)
        return compare(u + 0.1235962 / edge, v + 0.14588318 / edge);
    constexpr double disk[8][2] = {{0.0617981, 0.07294159}, {0.6470215, 0.7474022}, {-0.5987766, -0.7512833},
        {-0.693034, 0.6913887}, {0.6987045, -0.6843052}, {-0.9402866, 0.04474335}, {0.8934509, 0.07369385},
        {0.1592735, -0.9686295}};
    double visibility = 0;
    for (const auto& tap : disk)
        visibility += compare(u + tap[0] * 2.0 / edge, v + tap[1] * 2.0 / edge);
    return visibility / 8;
}

struct Expected
{
    local_fixture::LightImage image;
    size_t shadowed = 0; // scored pixels with visibility below one, per cascade below
    size_t cascade[3]{};
};

// maps[c] is the expected depth of cascade c.
inline Expected expected(const vk_frame::SunShadows& sun, const sun_fixture::Expected (&maps)[3], uint32_t quality,
    const local_fixture::Tolerance& tolerance)
{
    using namespace local_fixture;
    Expected out;
    out.image.rgb.assign(size_t{kWidth} * kHeight * 3, 0.f);
    out.image.slack = out.image.rgb;
    out.image.scored.assign(size_t{kWidth} * kHeight, 1);
    const float ag[4] = {kAlbedoGloss[0] / 255.f, kAlbedoGloss[1] / 255.f, kAlbedoGloss[2] / 255.f, kAlbedoGloss[3] / 255.f};
    const V3 N{kNormal[0], kNormal[1], kNormal[2]};
    const V3 toSun{-kSunDirection[0], -kSunDirection[1], -kSunDirection[2]};
    const float raw[3] = {kSunColor[0], kSunColor[1], kSunColor[2]};
    const V3 color = linearize({kSunColor[0], kSunColor[1], kSunColor[2]});
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            const size_t at = size_t{y} * kWidth + x;
            if (!objectId(x))
                continue;
            const float ndcX = (x + 0.5f) / kWidth * 2.f - 1.f;
            const float ndcY = (1.f - (y + 0.5f) / kHeight) * 2.f - 1.f;
            const V3 P{ndcX * kReceiverZ / kProjectionX, ndcY * kReceiverZ / kProjectionY, kReceiverZ};
            const V3 Ps = P + N * 0.015f;
            bool scored = true;
            uint32_t cascade = 2;
            for (uint32_t c = 0; c < 2; ++c)
            {
                const float rx = std::abs(P.x) / kSelectHalf[c][0], ry = std::abs(P.y) / kSelectHalf[c][1];
                scored &= std::abs(rx - 1.f) > 0.003f && std::abs(ry - 1.f) > 0.003f;
                if (rx <= 1.f && ry <= 1.f)
                {
                    cascade = c;
                    break;
                }
            }
            const float* m = sun.shadow[cascade];
            const double u = double{Ps.x} * m[0] + m[12], v = double{Ps.y} * m[5] + m[13];
            double visibility = filter(maps[cascade], u, v, Ps.z * m[10] + m[14], quality, scored);
            if (cascade == 2)
            {
                double fade = 1;
                for (const double side : {u, 1 - u, v, 1 - v})
                {
                    const double t = std::clamp(side / 0.1, 0.0, 1.0);
                    fade *= t * t * (3 - 2 * t);
                }
                visibility = 1 + (visibility - 1) * fade;
            }
            const V3 V = normalize(Ps * -1.f);
            const V3 full = color * directShade(N, V, toSun, ag, kSunColor[3], raw);
            const float shade = std::pow(static_cast<float>(visibility), 2.2f);
            const float whole[3] = {full.x, full.y, full.z};
            for (size_t c = 0; c < 3; ++c)
            {
                out.image.rgb[at * 3 + c] = whole[c] * shade;
                if (visibility > 0 && visibility < 1)
                    out.image.slack[at * 3 + c] = static_cast<float>(tolerance.filter) * whole[c];
            }
            out.image.scored[at] = scored;
            if (scored && visibility < 1)
            {
                ++out.shadowed;
                ++out.cascade[cascade];
            }
        }
    return out;
}

// The maps of casters that draw nothing: every texel clear.
inline sun_fixture::Expected cleared(const sun_fixture::Expected& map)
{
    sun_fixture::Expected out = map;
    std::fill(out.code.begin(), out.code.end(), 0xFFFFFFu);
    std::fill(out.scored.begin(), out.scored.end(), uint8_t{1});
    return out;
}
}
