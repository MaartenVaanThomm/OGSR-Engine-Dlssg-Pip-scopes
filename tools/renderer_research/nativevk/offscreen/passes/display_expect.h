#pragma once
// CPU expectation of the V5 display passes: sun shafts, blur, SSFX bloom, final
// combine and sun gradient sprite. Ported from the R4 shaders under
// Game/Resources_SoC_1.0006/gamedata/shaders/r3 (file named at each function).
// std only, no Vulkan.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "display_input.h"

namespace display
{
struct F4
{
    float x = 0, y = 0, z = 0, w = 0;
    float& operator[](int i) { return i == 0 ? x : i == 1 ? y : i == 2 ? z : w; }
    float operator[](int i) const { return i == 0 ? x : i == 1 ? y : i == 2 ? z : w; }
};
inline F4 operator+(F4 a, F4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
inline F4 operator*(F4 a, float s) { return {a.x * s, a.y * s, a.z * s, a.w * s}; }
struct F3
{
    float x = 0, y = 0, z = 0;
};

// Storage formats of the targets. store() applies the conversion a write does.
enum class Format { unorm8, half, full };

inline float saturate(float v) { return v > 0.f ? (v < 1.f ? v : 1.f) : 0.f; } // NaN -> 0
inline float roundHalf(float v)
{
    if (v == 0.f || !std::isfinite(v))
        return v;
    int exponent = 0;
    std::frexp(v, &exponent); // |v| in [2^(exponent-1), 2^exponent)
    const int step = std::max(exponent - 11, -24);
    const float r = std::ldexp(std::nearbyint(std::ldexp(v, -step)), step);
    return std::clamp(r, -65504.f, 65504.f);
}
inline float convert(float v, Format format)
{
    if (format == Format::unorm8)
        return std::floor(saturate(v) * 255.f + .5f) / 255.f;
    return format == Format::half ? roundHalf(v) : v;
}

struct Image
{
    int width = 0, height = 0;
    Format format = Format::full;
    std::vector<F4> texels;
    Image() = default;
    Image(int w, int h, Format f) : width(w), height(h), format(f), texels(size_t(w) * h) {}
    F4& at(int x, int y) { return texels[size_t(y) * width + x]; }
    const F4& at(int x, int y) const { return texels[size_t(y) * width + x]; }
    void store(int x, int y, F4 v)
    {
        for (int i = 0; i < 4; ++i)
            v[i] = convert(v[i], format);
        at(x, y) = v;
    }
    // Texture2D::Load: integer texel, zero outside.
    F4 load(int x, int y) const { return x < 0 || y < 0 || x >= width || y >= height ? F4{} : at(x, y); }
    F4 fetch(int x, int y, bool wrap) const
    {
        x = wrap ? ((x % width) + width) % width : std::clamp(x, 0, width - 1);
        y = wrap ? ((y % height) + height) % height : std::clamp(y, 0, height - 1);
        return at(x, y);
    }
    // Level 0 point sample, clamp (smp_nofilter) or wrap (smp_jitter).
    F4 point(float u, float v, bool wrap) const
    {
        return fetch(int(std::floor(u * width)), int(std::floor(v * height)), wrap);
    }
    // Level 0 bilinear, clamp (smp_rtlinear) or wrap (smp_linear, smp_base).
    F4 linear(float u, float v, bool wrap) const
    {
        const float px = u * width - .5f, py = v * height - .5f;
        const float fx = px - std::floor(px), fy = py - std::floor(py);
        const int x0 = int(std::floor(px)), y0 = int(std::floor(py));
        return (fetch(x0, y0, wrap) * (1 - fx) + fetch(x0 + 1, y0, wrap) * fx) * (1 - fy) +
            (fetch(x0, y0 + 1, wrap) * (1 - fx) + fetch(x0 + 1, y0 + 1, wrap) * fx) * fy;
    }
};

template <class Shader>
Image fullscreen(int width, int height, Format format, Shader&& shader)
{
    Image out(width, height, format);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            out.store(x, y, shader((x + .5f) / width, (y + .5f) / height, x, y));
    return out;
}

inline F4 mul(const float (&m)[16], float x, float y, float z) // row vector, w = 1
{
    F4 r;
    for (int i = 0; i < 4; ++i)
        r[i] = x * m[i] + y * m[4 + i] + z * m[8 + i] + m[12 + i];
    return r;
}
inline float frac(float v) { return v - std::floor(v); }
inline float dot3(F3 a, F3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float luminance(F3 c) { return dot3(c, {.2125f, .7154f, .0721f}); }
inline F3 rgb(F4 v) { return {v.x, v.y, v.z}; }

// ---------------------------------------------------------------- sun shafts
// RenderTargetPhaseSSSS.cpp:55-93, effects_ss_sunshafts_ogse.s.
// FARPLANE is the constant 180 of ogse_functions.h, not Display::farPlane.
constexpr float shaftFarPlane = 180.f;

// ssss_ogse_mask.ps. position is the render-size g-buffer position.
inline F4 shaftMask(const Image& position, float u, float v)
{
    const float iw = 1.f / position.width, ih = 1.f / position.height;
    const float offsets[3][2] = {{0, 1.f}, {1.f, .65f}, {-1.f, .65f}};
    float depth[3];
    for (int i = 0; i < 3; ++i)
    {
        // int() truncates towards zero, so -0.5 still reads column 0.
        const float z = position.load(int((u + offsets[i][0] * iw) * position.width),
                                      int((v + offsets[i][1] * ih) * position.height)).z;
        depth[i] = saturate(z / shaftFarPlane) * (z >= .001f ? 1.f : 0.f);
    }
    const float mean = (depth[0] + depth[1] + depth[2]) * .333f;
    const float open = saturate(1 - mean * 1000);
    return {open, open, open, mean};
}

struct SunScreen
{
    float u, v, angleCos;
};
inline SunScreen sunScreen(const Display& d, const View& view)
{
    const F3 dir{d.sunDirection[0], d.sunDirection[1], d.sunDirection[2]};
    const float distance = shaftFarPlane / std::sqrt(1.f - dir.y * dir.y);
    const F4 p = mul(view.viewProjection, distance * dir.x + view.eye[0], distance * dir.y + view.eye[1],
        distance * dir.z + view.eye[2]);
    const float cosine = -dot3({view.eyeDirection[0], view.eyeDirection[1], view.eyeDirection[2]}, dir) /
        std::sqrt(dot3(dir, dir));
    return {(p.x + p.w) * .5f / p.w, (p.w - p.y) * .5f / p.w, cosine};
}

// ssss_ogse_blur.ps. sampleSize is 1.0, 0.7, 0.3 for the three passes.
inline F4 shaftBlur(const Image& source, const Display& d, const View& view, float sampleSize, float u, float v)
{
    const SunShafts& s = *d.shafts;
    const float len = .2f, count = 55 * len; // 11: taps 1..10
    const SunScreen sun = sunScreen(d, view);
    const float aspect = 1.333f * source.height / source.width;
    float vx = sun.u - u, vy = sun.v - v;
    const float fade = saturate(saturate(sun.angleCos) *
        saturate(1.f - saturate(std::hypot(vx, vy * aspect) / s.radius)));
    float tu = u, tv = v;
    const auto load = [&] { return source.load(int(tu * source.width), int(tv * source.height)); };
    F4 accum = load();
    const float scale = sun.angleCos * sampleSize * s.length * len;
    vx *= scale;
    vy *= scale;
    for (int i = 1; i < count; ++i)
    {
        tu += vx;
        tv += vy;
        const F4 t = load();
        const float weight = 1 - i / count;
        accum = accum + F4{t.x * weight, t.y * weight, t.z * weight, 0};
    }
    accum = accum * (1.f / count);
    F4 color{accum.x * 2 * fade, accum.y * 2 * fade, accum.z * 2 * fade, accum.w * 2};
    color.w += saturate(sun.angleCos * .1f + .9f) - .99999f;
    return color;
}

// ssss_ogse_final.ps. scene is postprocess0; the result goes to generic_combine.
inline F4 shaftFinal(const Image& scene, const Image& shafts, const Image& position, const Display& d,
    const View& view, float u, float v)
{
    const SunShafts& s = *d.shafts;
    const SunScreen sun = sunScreen(d, view);
    float dx = sun.u - u, dy = sun.v - v;
    const float n = std::hypot(dx, dy);
    if (n > 0)
    {
        dx /= n;
        dy /= n;
    }
    const float ou = dy / scene.width, ov = dx / scene.height; // direction.yx * screen_res.zw
    const F4 smooth = shafts.linear(u, v, false) * .5f + shafts.linear(u + ou, v + ov, false) * .25f +
        shafts.linear(u - ou, v - ov, false) * .25f;
    float dust = 0;
    if (s.jitterHq && s.jitter0 && s.jitter1)
    {
        // The L_sun_dir_e scroll offset is not in the draft; taken as 0.
        const float size = 8 / .7f, time = d.timeSeconds * .01f * .4f;
        const float jx = s.jitter0->point(u * size, (v + time) * size, true).x;
        const float jy = s.jitter1->point((u + time) * size, v * size, true).y;
        const float jz = saturate(s.jitterHq->point(u, v, true).x);
        dust = saturate(jx * jy * jz) * 2.f;
    }
    float depth = position.load(int(u * position.width), int(v * position.height)).z;
    if (depth < .00001f)
        depth = 10000.f;
    const float sky = depth <= .001f ? 1.f : 0.f;
    dust = dust * ((1 - saturate(depth * .2f)) * (1 - sky)) + 1;
    const F4 img = scene.linear(u, v, false);
    F4 out{0, 0, 0, 1};
    for (int i = 0; i < 3; ++i)
        out[i] = img[i] + smooth[i] * d.sunColor[i] * (1 - img[i]) * s.intensity * dust;
    return out;
}

struct Shafts
{
    Image mask, pass1, pass2, pass3, combined;
};
// target: the mask and blur targets (R4: unorm8). combine: the combined scene (R4: half).
inline Shafts shafts(const Image& scene, const Image& position, const Display& d, const View& view,
    Format target = Format::unorm8, Format combine = Format::half)
{
    Shafts r;
    const int w = scene.width, h = scene.height;
    r.mask = fullscreen(w, h, target, [&](float u, float v, int, int) { return shaftMask(position, u, v); });
    const auto blurStep = [&](const Image& in, float size) {
        return fullscreen(w, h, target, [&](float u, float v, int, int) { return shaftBlur(in, d, view, size, u, v); });
    };
    r.pass1 = blurStep(r.mask, 1.f);
    r.pass2 = blurStep(r.pass1, .7f);
    r.pass3 = blurStep(r.pass2, .3f);
    r.combined = fullscreen(w, h, combine,
        [&](float u, float v, int, int) { return shaftFinal(scene, r.pass3, position, d, view, u, v); });
    return r;
}

// ---------------------------------------------------------------- blur
// rendertarget_phase_blur.cpp:10-11, ogsr_blur.ps -> SSFX_Blur(tc, 0.25).
// screenW/H is screen_res (display size); noise and offsets use it, not the target.
inline F4 spiralBlur(const Image& source, int screenW, int screenH, float u, float v)
{
    const float nx = frac(u / 2.f * screenW), ny = frac(v / 2.f * screenH);
    const float noise = frac(52.9829189f * frac(.06711056f * nx + .00583715f * ny));
    const float radius = .25f * noise * 6.28f;
    float ox = radius, oy = radius, r = .9f;
    F4 sum;
    for (int i = 0; i < 16; ++i)
    {
        r += 1.f / r;
        // mul(rowVector, {a b; c e})
        const float a = -.666276f, b = .745705f, c = -.745705f, e = -.666276f;
        const float x = ox * a + oy * c, y = ox * b + oy * e;
        ox = x;
        oy = y;
        sum = sum + source.linear(u + ox * (r - 1.f) / screenW, v + oy * (r - 1.f) / screenH, false);
    }
    F4 out = sum * (1.f / 16.f);
    out.w = 1;
    return out;
}

struct Blur
{
    Image horizontal, vertical; // blur_h_2, blur_2
};
inline Blur blur(const Image& scene, Format target = Format::unorm8)
{
    const int w = scene.width / 2, h = scene.height / 2;
    Blur r;
    r.horizontal = fullscreen(w, h, target,
        [&](float u, float v, int, int) { return spiralBlur(scene, scene.width, scene.height, u, v); });
    r.vertical = fullscreen(w, h, target,
        [&](float u, float v, int, int) { return spiralBlur(r.horizontal, scene.width, scene.height, u, v); });
    return r;
}

// ---------------------------------------------------------------- ACES LMT and blend_soft
// common_functions.h:44, ACES_LMT.h, ACES_Color_Grading.h, ACES_settings.h.
inline F3 transform(const float (&m)[9], F3 v)
{
    return {m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z,
        m[6] * v.x + m[7] * v.y + m[8] * v.z};
}
inline F3 acesLmt(F3 value, const Display& d)
{
    static constexpr float ap0ToAp1[9] = {1.4514393161f, -0.2365107469f, -0.2149285693f, -0.0765537734f,
        1.1762296998f, -0.0996759264f, 0.0083161484f, -0.0060324498f, 0.9977163014f};
    static constexpr float ap1ToAp0[9] = {0.6954522414f, 0.1406786965f, 0.1638690622f, 0.0447945634f,
        0.8596711185f, 0.0955343182f, -0.0055258826f, 0.0040252103f, 1.0015006723f};
    // mul(vector, correctionMatrix): the columns of the HLSL initialiser.
    static constexpr float blueFix[9] = {0.9404372683f, -0.0183068787f, 0.0778696104f, 0.0083786969f,
        0.8286599939f, 0.1629613092f, 0.0005471261f, -0.0008833746f, 1.0003362486f};
    if (d.aces)
        value = transform(ap0ToAp1, value);
    float c[3] = {value.x, value.y, value.z};
    for (int i = 0; i < 3; ++i)
    {
        float x = std::clamp(c[i], 0.f, 65504.f);
        x = x < .00003051757f ? (std::log2(.00001525878f + x * .5f) + 9.72f) / 17.52f
                              : (std::log2(x) + 9.72f) / 17.52f;
        x *= d.exposure;
        const float sign = x >= 0 ? 1.f : -1.f;
        c[i] = std::pow(std::fabs(x), 2 * (1 - d.grading[i])) * sign;
    }
    const float l = luminance({c[0], c[1], c[2]});
    for (int i = 0; i < 3; ++i)
    {
        float x = l + d.saturation * (c[i] - l);
        x = x < -.3013698630f ? (std::exp2(x * 17.52f - 9.72f) - .00001525878f) * 2 : std::exp2(x * 17.52f - 9.72f);
        x = std::clamp(x, 0.f, 65504.f);
        c[i] = std::pow(x, .7f) * .18f / std::pow(.18f, .7f);
    }
    value = {c[0], c[1], c[2]};
    if (d.aces)
        value = transform(blueFix, transform(ap1ToAp0, value));
    return value;
}
inline F3 blendSoft(F3 a, F3 b, const Display& d)
{
    const F3 linearB{std::pow(std::max(0.f, b.x), 2.2f), std::pow(std::max(0.f, b.y), 2.2f),
        std::pow(std::max(0.f, b.z), 2.2f)};
    const F3 g = acesLmt(linearB, d);
    const float in[3] = {a.x, a.y, a.z}, add[3] = {g.x, g.y, g.z};
    float out[3];
    for (int i = 0; i < 3; ++i)
    {
        float v = std::pow(std::max(0.f, in[i]), 2.2f);
        v /= std::max(.004f, 1 - v);
        v = std::pow(v, .7f) * .18f / std::pow(.18f, .7f);
        v += add[i];
        // pow of a negative base is undefined in R4; fixtures must not reach it.
        v = std::pow(std::max(0.f, v), 1.42857f) * .18f / std::pow(.18f, 1.42857f);
        v /= 1 + v;
        out[i] = std::pow(std::max(0.f, v), .45454545f);
    }
    return {out[0], out[1], out[2]};
}

// ---------------------------------------------------------------- SSFX bloom
// r4_rendertarget_phase_bloom.cpp:97-169. The mask branch is off on vanilla.
// ogsr_bloom.ps.
inline F4 bloomBuild(const Image& blur2, const Image& emissive, const Image& position, const Display& d,
    float u, float v)
{
    const F4 scene = blur2.linear(u, v, true), e = emissive.linear(u, v, true);
    const float sky = position.point(u, v, false).z <= .001f ? d.bloom[3] : 1.f;
    F4 out;
    for (int i = 0; i < 3; ++i)
        out[i] = saturate(std::pow(std::fabs(scene[i] * sky), d.bloom[0]) + e[i]);
    out.w = e.x + e.y + e.z;
    return out;
}
// ogsr_bloom_downsample.ps. setup is (displayW / scale, displayH / scale), fractional.
inline F4 bloomDown(const Image& in, float setupW, float setupH, float radius, float u, float v)
{
    const float hx = 1.f / setupW * .5f * radius, hy = 1.f / setupH * .5f * radius;
    F4 c = in.linear(u, v, false) * 4.f;
    c = c + in.linear(u - hx, v + hy, false);
    c = c + in.linear(u + hx, v + hy, false);
    c = c + in.linear(u + hx, v - hy, false);
    c = c + in.linear(u - hx, v - hy, false);
    return c * (1.f / 8.f);
}
// ogsr_bloom_upsample.ps.
inline F4 bloomUp(const Image& bloom, const Image& down, float setupW, float setupH, float radius, float u, float v)
{
    const float px = 1.f / setupW * radius, py = 1.f / setupH * radius;
    F4 c;
    for (int y = 1; y >= -1; --y)
        for (int x = -1; x <= 1; ++x)
            c = c + bloom.linear(u + x * px, v + y * py, false);
    // Coords[1], [3], [5], [7]
    c = c + down.linear(u, v + py, false);
    c = c + down.linear(u - px, v, false);
    c = c + down.linear(u + px, v, false);
    c = c + down.linear(u, v - py, false);
    c = c * (1.f / 13.f);
    for (int i = 0; i < 4; ++i)
        c[i] = saturate(c[i]);
    return c;
}
// ogsr_bloom_combine.ps. screen is the display size.
inline F4 bloomCombine(const Image& up2, const Display& d, int screenW, int screenH, float u, float v)
{
    F4 bloom = up2.linear(u, v, false);
    bloom.x = up2.linear(u + 4.5f / screenW, v + 5.3f / screenH, false).x;
    bloom.z = up2.linear(u - 3.2f / screenW, v - 4.1f / screenH, false).z;
    for (int i = 0; i < 4; ++i)
        bloom[i] = std::pow(std::fabs(bloom[i]), .5f);
    const auto uncharted = [](float x) {
        const float A = .15f, B = .5f, C = .1f, D = .2f, E = .02f, F = .3f;
        return (x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F) - E / F;
    };
    float m[3];
    for (int i = 0; i < 3; ++i)
        m[i] = uncharted(saturate(bloom[i] * (1 + bloom.w)) * d.bloom[1]) / uncharted(11.2f);
    const float l = luminance({m[0], m[1], m[2]});
    for (int i = 0; i < 3; ++i)
        m[i] = l + (m[i] - l) * d.blur[1]; // vibrance
    // Dirt is multiplied by mask_control.x = 0; blend_soft with black stays.
    const F3 c = blendSoft({m[0], m[1], m[2]}, {0, 0, 0}, d);
    return {c.x, c.y, c.z, 1};
}

struct Bloom
{
    Image build;
    std::array<Image, 6> down;
    std::array<Image, 5> up; // 32, 16, 8, 4, 2
    Image result;            // ssfx_bloom1 after the combine
};
inline Bloom bloom(const Image& blur2, const Image& emissive, const Image& position, const Display& d,
    int displayW, int displayH, Format target = Format::half)
{
    Bloom r;
    r.build = fullscreen(displayW / 2, displayH / 2, target,
        [&](float u, float v, int, int) { return bloomBuild(blur2, emissive, position, d, u, v); });
    const Image* in = &r.build;
    for (int i = 0; i < 6; ++i)
    {
        const int s = 2 << i;
        const float sw = float(displayW) / s, sh = float(displayH) / s;
        r.down[i] = fullscreen(displayW / s, displayH / s, target,
            [&](float u, float v, int, int) { return bloomDown(*in, sw, sh, d.blur[0], u, v); });
        in = &r.down[i];
    }
    const Image* small = &r.down[5];
    for (int i = 0; i < 5; ++i)
    {
        const int s = 32 >> i;
        const float sw = float(displayW) / s, sh = float(displayH) / s;
        // ogsr_bloom_upsample.s: pass 0 binds tmp64 twice, later passes the
        // previous result and the downsample one level below the destination.
        const Image& detail = i == 0 ? r.down[5] : r.down[5 - i];
        r.up[i] = fullscreen(displayW / s, displayH / s, target,
            [&](float u, float v, int, int) { return bloomUp(*small, detail, sw, sh, d.blur[0], u, v); });
        small = &r.up[i];
    }
    r.result = fullscreen(displayW / 2, displayH / 2, target,
        [&](float u, float v, int, int) { return bloomCombine(r.up[4], d, displayW, displayH, u, v); });
    return r;
}

// ---------------------------------------------------------------- final combine
// combine_2_naa.ps with SSFX_BLOOM, effects_flare.h, img_corrections.h.
inline float smoothstepf(float a, float b, float x)
{
    const float t = saturate((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}
// generate_flare. The lamp flare texture s_flares is empty (lamp flares are refused).
inline F3 sunFlare(const Display& d, const View& view, int w, int h, float u, float v)
{
    const float aspectW = float(w) / h, aspectH = float(h) / w;
    // get_sun_uv: 100 / rsqrt(), so the distance is 100 * sqrt(1 - y*y).
    const F3 dir{d.sunDirection[0], d.sunDirection[1], d.sunDirection[2]};
    const float distance = 100.f * std::sqrt(1.f - dir.y * dir.y);
    const F4 p = mul(view.viewProjection, distance * dir.x + view.eye[0], distance * dir.y + view.eye[1],
        distance * dir.z + view.eye[2]);
    float su = -1, sv = -1;
    if (p.w <= 0)
    {
        su = (p.x + p.w) * .5f / p.w;
        sv = (p.w - p.y) * .5f / p.w;
    }
    const auto disc = [&](float x, float y) { // mainImageA(x, y).xyz
        const float ax = (x - .5f) * aspectW + (su - .5f) * aspectW, ay = (y - .5f) + (sv - .5f);
        const float c = smoothstepf(.02f, 0.f, std::hypot(ax, ay));
        return F3{c, .656f * c, .3f * c};
    };
    const auto ghosts = [&](float tu, float tv) { // generate_ghosts
        const float iu = 1 - tu, iv = 1 - tv;
        const float gx = (.5f - iu) * .35f, gy = (.5f - iv) * .35f;
        F3 sum;
        for (int i = 0; i < 7; ++i)
        {
            const float a = frac(iu + gx * i), b = frac(iv + gy * i);
            const float weight = 1 - smoothstepf(0.f, .15f, std::hypot(a - .5f, b - .5f));
            const F3 s = disc(a, b);
            sum = {sum.x + s.x * weight, sum.y + s.y * weight, sum.z + s.z * weight};
        }
        float hx = (.5f - iu) / aspectH, hy = .5f - iv;
        const float n = std::hypot(hx, hy);
        hx = hx / n * aspectH;
        hy = hy / n;
        const float wu = (iu - .5f) / aspectH + .5f;
        const float window = std::min(std::fabs(std::hypot(wu - .5f, iv - .5f) - .3f) / .165f, 1.f);
        const float halo = 1 - window * window * (3 - 2 * window);
        const F3 h3 = disc(iu + hx * .3f, iv + hy * .3f);
        // generate_starburst
        const float bu = iu * aspectW, angle = std::atan2(iv, bu);
        const float noise = d.blueNoise->linear(std::cos(angle) / 3.14f * 64, std::sin(angle) / 3.14f * 64, true).x;
        const float radius = std::hypot(bu, iv);
        const float burst = smoothstepf(0.f, noise, radius / 4) * (radius / 2);
        return F3{sum.x + h3.x * halo * burst, sum.y + h3.y * halo * burst, sum.z + h3.z * halo * burst};
    };
    const float ca = std::hypot(u - .5f, v - .5f) * .0085f;
    const float c[3] = {ghosts(u + ca, v + ca).x, ghosts(u, v).y, ghosts(u - ca, v - ca).z};
    float o[3];
    for (int i = 0; i < 3; ++i)
        o[i] = std::pow(c[i] / (1 + c[i]), .5f) * (d.sunColor[i] * .2f) * d.flareBlend;
    return {o[0], o[1], o[2]};
}
inline F3 imageCorrections(F3 img, const Display& d)
{
    float c[3] = {img.x * d.exposure, img.y * d.exposure, img.z * d.exposure};
    if (d.grading[0] > 0 || d.grading[1] > 0 || d.grading[2] > 0)
    {
        const float l = luminance({c[0], c[1], c[2]});
        for (int i = 0; i < 3; ++i)
        {
            float k = d.grading[i] * saturate(l * 2);
            k = k + (1 - k) * (saturate(l - .5f) * 2);
            c[i] = saturate(c[i] + (k - c[i]) * saturate(l * .15f));
        }
    }
    const float l = luminance({c[0], c[1], c[2]});
    for (int i = 0; i < 3; ++i)
        c[i] = std::pow(saturate(c[i] + (l - c[i]) * (1 - d.saturation)), 1 / d.gamma);
    return {c[0], c[1], c[2]};
}
// scene is postprocess0 (Load), bloom is ssfx_bloom1 (smp_rtlinear).
inline Image finalCombine(const Image& scene, const Image& bloomImage, const Display& d, const View& view,
    Format target = Format::half)
{
    return fullscreen(scene.width, scene.height, target, [&](float u, float v, int x, int y) {
        const F4 b = bloomImage.linear(u, v, false);
        F3 img = blendSoft(rgb(scene.load(x, y)), {b.x * b.w, b.y * b.w, b.z * b.w}, d);
        if (d.flareBlend > 0)
        {
            const F3 f = sunFlare(d, view, scene.width, scene.height, u, v);
            img = {img.x + f.x, img.y + f.y, img.z + f.z};
        }
        img = imageCorrections(img, d);
        return F4{img.x, img.y, img.z, 1};
    });
}

// ---------------------------------------------------------------- sun sprite
// dxLensFlareRender.cpp:92-116 (gradient), effects_sun.vs/.ps/.s: srcalpha/one,
// no depth buffer bound. Draws over generic_combine after its copy to postprocess0.
// unscored marks pixels within edgePixels of the quad's outline.
inline void flareSprite(Image& target, const Image& position, const FlareQuad& quad, const View& view,
    float edgePixels = .05f, std::vector<uint8_t>* covered = nullptr, std::vector<uint8_t>* unscored = nullptr)
{
    struct Vertex
    {
        float x, y, inverseW, u, v;
    } p[4];
    const float uv[4][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}};
    for (int i = 0; i < 4; ++i)
    {
        const F4 c = mul(view.viewProjection, quad.corners[i][0], quad.corners[i][1], quad.corners[i][2]);
        p[i] = {(c.x / c.w * .5f + .5f) * target.width, (.5f - c.y / c.w * .5f) * target.height, 1 / c.w,
            uv[i][0], uv[i][1]};
    }
    float color[4];
    for (int i = 0; i < 4; ++i) // D3DCOLOR: Fcolor::get() floors to a byte.
        color[i] = std::clamp(std::floor(quad.color[i] * 255.f), 0.f, 255.f) / 255.f;
    if (covered)
        covered->assign(target.texels.size(), 0);
    if (unscored)
        unscored->assign(target.texels.size(), 0);
    const int triangles[2][3] = {{0, 1, 2}, {2, 1, 3}};
    const int outline[4][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}};
    for (int y = 0; y < target.height; ++y)
        for (int x = 0; x < target.width; ++x)
        {
            const float px = x + .5f, py = y + .5f;
            const size_t index = size_t(y) * target.width + x;
            if (unscored)
                for (const auto& e : outline)
                {
                    const Vertex &a = p[e[0]], &b = p[e[1]];
                    const float ex = b.x - a.x, ey = b.y - a.y;
                    const float t = saturate(((px - a.x) * ex + (py - a.y) * ey) / (ex * ex + ey * ey));
                    if (std::hypot(px - a.x - t * ex, py - a.y - t * ey) < edgePixels)
                        (*unscored)[index] = 1;
                }
            for (const auto& tri : triangles)
            {
                const Vertex &a = p[tri[0]], &b = p[tri[1]], &c = p[tri[2]];
                const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                const float wb = ((px - a.x) * (c.y - a.y) - (py - a.y) * (c.x - a.x)) / area;
                const float wc = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) / area;
                const float wa = 1 - wb - wc;
                if (wa < 0 || wb < 0 || wc < 0)
                    continue;
                float depth = position.load(x, y).z;
                if (depth < .01f)
                    depth = 100000.f;
                if (depth - 1.7f >= 0)
                {
                    const float w = wa * a.inverseW + wb * b.inverseW + wc * c.inverseW;
                    const float tu = (wa * a.u * a.inverseW + wb * b.u * b.inverseW + wc * c.u * c.inverseW) / w;
                    const float tv = (wa * a.v * a.inverseW + wb * b.v * b.inverseW + wc * c.v * c.inverseW) / w;
                    const F4 texel = quad.image->linear(tu, tv, true);
                    F4 source;
                    for (int i = 0; i < 4; ++i)
                        source[i] = texel[i] * color[i];
                    target.store(x, y, source * saturate(source.w) + target.at(x, y));
                    if (covered)
                        (*covered)[index] = 1;
                }
                break;
            }
        }
}
}
