#pragma once
// The whole display chain on the CPU: exposure, tone map, the V5 display
// passes and phase_pp over a run of frames with the exposure history.
// Standard library only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "display_fixture.h"
#include "exposure_fixture.h"

namespace chain_fixture
{
using display::F4;
using display::Format;
using display::Image;

constexpr int width = 320, height = 180, smallWidth = 256, smallHeight = 144;

// phase_pp inputs. Colours are D3DCOLOR (ARGB); alpha: noise and grey amount.
constexpr uint32_t postColor = 0x40906070u, postGray = 0x80502010u;
constexpr float postBrightness[3]{.02f, -.01f, .03f};
constexpr float postNoise[4]{.34375f, .21875f, 20.34375f, 12.21875f}; // u0 v0 u1 v1
inline void postBase(int w, int h, float (&base0)[4], float (&base1)[4]) // half pixel, small duality
{
    const float u = .5f / w, v = .5f / h, du = .03f, dv = .02f;
    const float a[4]{u, v, 1 + u - du, 1 + v - dv}, b[4]{u + du, v + dv, 1 + u, 1 + v};
    std::copy(a, a + 4, base0);
    std::copy(b, b + 4, base1);
}

inline Image scene(int w, int h, float level)
{
    Image image = display::fixture::blocks(w, h, 12, 1, .9f, Format::half);
    for (F4& t : image.texels)
        for (int c = 0; c < 3; ++c)
            t[c] = display::roundHalf(t[c] * level);
    return image;
}
// As display::fixture::position, with every boundary on an even pixel: the four
// depth texels under a bloom pixel agree, so no sample is a tie.
inline Image position(int w, int h)
{
    Image image(w, h, Format::half);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            float z = 0;
            if (y >= 120)
                z = 40.f;
            if ((x / 24) % 3 == 0 && y >= 60)
                z = 9.f;
            if (x >= 130 && x < 250 && y >= 60 && y < 100)
                z = display::roundHalf(1.2f);
            image.store(x, y, {0, 0, z, 1});
        }
    return image;
}
inline Image grain() { return display::fixture::blocks(16, 16, 1, 21, .8f, Format::unorm8); }

// The emissive quad: NDC x -.5 to -.25, y .2 to .6 at depth .5. The depth
// buffer holds 1, and .25 left of x = .3125 * width, which hides that part.
constexpr float emissiveLeft = -.5f, emissiveRight = -.25f, emissiveBottom = .2f, emissiveTop = .6f;
constexpr uint8_t emissiveTexel[4]{200, 120, 60, 255};
inline Image emissive(int w, int h)
{
    Image image(w, h, Format::unorm8);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float ndcX = (x + .5f) / w * 2 - 1, ndcY = 1 - (y + .5f) / h * 2;
            F4 value{};
            if (ndcX >= emissiveLeft && ndcX < emissiveRight && ndcY > emissiveBottom && ndcY < emissiveTop &&
                x + .5f >= .3125f * w)
            {
                for (int c = 0; c < 3; ++c)
                    value[c] = std::pow(emissiveTexel[c] / 255.f, 2.2f);
                value.w = 1 - 2 * .2f; // accum_emissivel.ps, m_affects.x .2
            }
            image.store(x, y, value);
        }
    return image;
}

// The exposure history, as the two pool images and the side written next.
struct History
{
    float pool[2]{exposure_fixture::kClear, exposure_fixture::kClear};
    int current = 1;
};

struct Frame
{
    Image emissive, toned, shafted, blurH, blurV, bloom, combined, output; // output: RGBA8
    float scale = 0;
};

// Writes this frame's scale into the history. A frame that reaches the queue
// is followed by history.current ^= 1; a dropped one is not computed at all.
inline Frame frame(History& history, int w, int h, float level, bool effects)
{
    namespace ex = exposure_fixture;
    Frame f;
    const display::fixture::Inputs in; // display settings, sun, sprite and images
    display::Display d = in.display;
    d.exposure = ex::kExposure;
    d.saturation = ex::kSaturation;
    std::copy(ex::kGrading, ex::kGrading + 3, d.grading);
    if (!effects)
    {
        d.shafts = nullptr;
        d.flare = nullptr;
    }
    const Image lit = scene(w, h, level), depth = position(w, h);

    ex::Frame luminance;
    luminance.bloom.resize(256 * 256 * 3);
    const float before = history.pool[history.current];
    for (int j = 0; j < 256; ++j)
        for (int i = 0; i < 256; ++i)
        {
            const float u = .5f / w + i / 256.f, v = .5f / h + j / 256.f, one = 1.f / 512.f;
            float sum[3]{};
            for (int tap = 0; tap < 4; ++tap)
            {
                const F4 s = lit.linear(u + (tap & 1) * one, v + (tap >> 1) * one, false);
                for (int c = 0; c < 3; ++c)
                    sum[c] += ex::toSrgb(ex::toLinear(s[c]) * before) / 9.f;
            }
            for (int c = 0; c < 3; ++c)
                luminance.bloom[(size_t(j) * 256 + i) * 3 + c] =
                    static_cast<uint8_t>(std::floor(display::saturate(sum[c] / 2.f) * 255.f + .5f));
        }
    ex::adapt(luminance, history.pool[history.current ^ 1]);
    f.scale = luminance.scale;
    history.pool[history.current] = f.scale;

    f.toned = Image(w, h, Format::half);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const F4 s = lit.at(x, y);
            const ex::Color c = ex::tonemap({s.x, s.y, s.z}, f.scale, (d.flags & 1u) != 0);
            f.toned.store(x, y, {c[0], c[1], c[2], s.w});
        }
    f.emissive = emissive(w, h);
    f.shafted = d.shafts ? display::shafts(f.toned, depth, d, in.camera).combined : f.toned;
    const display::Blur blurred = display::blur(f.shafted);
    f.blurH = blurred.horizontal;
    f.blurV = blurred.vertical;
    f.bloom = display::bloom(f.blurV, f.emissive, depth, d, w, h).result;
    f.combined = display::finalCombine(f.shafted, f.bloom, d, in.camera);
    if (d.flare)
        display::flareSprite(f.combined, depth, in.flare, in.camera);

    // postprocess.ps and r4_rendertarget_phase_PP.cpp, as phase_pp_fixture.h.
    const Image noise = grain();
    float base0[4], base1[4];
    postBase(w, h, base0, base1);
    const auto argb = [](uint32_t v) {
        return F4{((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f, (v >> 24) / 255.f};
    };
    const F4 color = argb(postColor), gray = argb(postGray);
    f.output = Image(w, h, Format::unorm8);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const float s = float(x) / w, t = float(y) / h;
            const auto at = [&](const float (&r)[4]) {
                return f.combined.linear(r[0] + (r[2] - r[0]) * s, r[1] + (r[3] - r[1]) * t, false);
            };
            const F4 a = at(base0), b = at(base1);
            const F4 dots = noise.linear(postNoise[0] + (postNoise[2] - postNoise[0]) * s,
                postNoise[1] + (postNoise[3] - postNoise[1]) * t, true);
            const float mean[3]{(a.x + b.x) * .5f, (a.y + b.y) * .5f, (a.z + b.z) * .5f};
            const float grey = mean[0] * gray.x + mean[1] * gray.y + mean[2] * gray.z;
            F4 out{0, 0, 0, 1};
            for (int c = 0; c < 3; ++c)
            {
                float v = grey + (mean[c] - grey) * gray.w;
                const float noised = v * dots[c] * 2.f;
                v = noised + (v - noised) * color.w;
                out[c] = (v * color[c] + postBrightness[c]) * 2.f;
            }
            f.output.store(x, y, out);
        }
    return f;
}

// Pixels of want with a channel further from got than absolute + relative * |want|.
inline size_t differing(const Image& want, const Image& got, float absolute, float relative)
{
    size_t wrong = 0;
    for (size_t i = 0; i < want.texels.size(); ++i)
    {
        bool bad = false;
        for (int c = 0; c < 4; ++c)
            bad |= !(std::fabs(got.texels[i][c] - want.texels[i][c]) <=
                absolute + relative * std::fabs(want.texels[i][c]));
        wrong += bad;
    }
    return wrong;
}
}
