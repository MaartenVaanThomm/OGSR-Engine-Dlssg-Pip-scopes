#pragma once
// A synthetic forward section (water, vert, base_lplanes, SelfLight) over
// banded screen inputs, and its CPU expectation. The expectation restates R4's
// r3 shaders water_regular (water.vs/water.ps, screenspace_water.h,
// screenspace_common.h, screenspace_common_ripples.h, screenspace_fog.h), vert
// and base_lplanes, with R4's state: back faces culled, clockwise front, depth
// LESS_OR_EQUAL without write, src alpha blending (base_lplanes: additive).
// SelfLight must change nothing. Standard library and vk_frame.h only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "raster_fixture.h"

#include "../../game/forward_plan.h"

#include <cstring>

namespace forward_fixture
{
using namespace raster_fixture;

constexpr uint32_t kEdge = 8, kCubeEdge = 16, kFrameImages = 4; // normal, noise, rain, caustics
constexpr float kColor[4]{0.125f, 0.25f, 0.375f, 0.5f};
constexpr float kTime = 3.f, kRain = 0.5f, kSkyBlend = 0.25f;
constexpr Rect kOccluder{100, 110, 24, 40}; // nearer depth over the water
constexpr float kOccluderDepth = 0.9f;

enum class Control : uint32_t
{
    None,
    CullNone,        // the wrong-wound water quad appears
    DepthAlways,     // the occluder is ignored
    RainOff,         // no ripples
    HeightFogOff,    // SSFX_FOG ignored
    Underground,     // the sky reflection is masked
    SkyHemi,         // sky tinted by L_hemi_color (no SSFX_MODEXE)
    SkyBlendIgnored, // one sky cube only
    PlaneUnswizzled, // base_lplanes without .zyx
    VertexSwizzled,  // vert with a swizzle it does not have
    Count
};
inline const char* name(Control c)
{
    static constexpr const char* names[] = {"none", "cull_none", "depth_always", "rain_off", "height_fog_off",
        "underground", "sky_hemi", "sky_blend_ignored", "plane_unswizzled", "vertex_swizzled"};
    static_assert(std::size(names) == static_cast<size_t>(Control::Count));
    return names[static_cast<uint32_t>(c)];
}

// ---- inputs ----

inline Texture pattern(uint32_t which)
{
    Texture t{kEdge, std::vector<uint8_t>(kEdge * kEdge * 4)};
    for (uint32_t y = 0; y < kEdge; ++y)
        for (uint32_t x = 0; x < kEdge; ++x)
        {
            uint8_t* p = &t.texels[(y * kEdge + x) * 4];
            const auto wave = [](uint32_t v) { return v < 4 ? v : 7 - v; };
            const uint32_t a = wave(x), b = wave(y);
            uint32_t c[4];
            switch (which)
            {
            case 0: c[0] = 60 + 30 * a, c[1] = 80 + 30 * b, c[2] = 160 + 10 * a, c[3] = 230; break; // base
            case 1: c[0] = 104 + 16 * a, c[1] = 104 + 16 * b, c[2] = 230, c[3] = 255; break;       // normal
            case 2: c[0] = 0, c[1] = 0, c[2] = 40 + 30 * a, c[3] = 255; break;                      // noise
            case 3: c[0] = 40 + 30 * x, c[1] = 40 + 60 * a, c[2] = 40 + 60 * b, c[3] = 36 * y; break; // rain
            default: c[0] = 60 + 50 * a, c[1] = 60 + 50 * b, c[2] = 140, c[3] = 255; break;         // caustics
            }
            for (int k = 0; k < 4; ++k)
                p[k] = static_cast<uint8_t>(c[k]);
        }
    return t;
}

// Cube face colours; cube b is cube a with channels rotated.
inline std::array<uint8_t, 4> cubeColour(uint32_t cube, uint32_t face)
{
    static constexpr uint8_t colours[6][3]{
        {250, 40, 40}, {40, 250, 40}, {60, 100, 220}, {200, 200, 20}, {20, 200, 200}, {140, 40, 200}};
    const uint8_t* c = colours[face];
    return cube ? std::array<uint8_t, 4>{c[1], c[2], c[0], 255} : std::array<uint8_t, 4>{c[0], c[1], c[2], 255};
}

struct Band
{
    Rect rect;
    float value[4];
};
// Later bands overwrite earlier ones; the first covers the screen. Every value
// is exact in half.
inline std::vector<Band> positionBands() // only z is read
{
    return {{{0, 0, kWidth, kHeight}, {0, 0, 13.f, 0}},
        {{64, 0, 64, kHeight}, {0, 0, 9.f, 0}},
        {{128, 0, 24, kHeight}, {0, 0, 1.f, 0}},  // a weapon in front of the water
        {{152, 0, 24, kHeight}, {0, 0, 0.f, 0}},  // sky
        {{176, 0, 80, kHeight}, {0, 0, 11.f, 0}},
        {{0, 144, 128, 48}, {0, 0, 5.f, 0}}};     // shallow near the camera
}
inline std::vector<Band> accumBands()
{
    return {{{0, 0, kWidth, kHeight}, {0, 0, 0, 0}}, {{0, 0, 112, kHeight}, {0.25f, 0.25f, 0.25f, 0}}};
}
inline std::vector<Band> sceneBands()
{
    std::vector<Band> bands{{{0, 0, kWidth, kHeight}, {0.25f, 0.5f, 0.75f, 1}}};
    for (uint32_t y = 0; y < kHeight; y += 32)
        for (uint32_t x = (y / 32 % 2) * 32; x < kWidth; x += 64)
            bands.push_back({{static_cast<int32_t>(x), static_cast<int32_t>(y), 32, 32},
                {static_cast<float>(x / 32 + 1) / 8.f, static_cast<float>(y / 32 + 1) / 8.f, 0.125f, 1}});
    return bands;
}
inline std::vector<std::array<float, 4>> plane(const std::vector<Band>& bands)
{
    std::vector<std::array<float, 4>> out(kPixels);
    for (const Band& b : bands)
        for (uint32_t y = 0; y < kHeight; ++y)
            for (uint32_t x = 0; x < kWidth; ++x)
                if (b.rect.contains(x, y))
                    std::memcpy(out[y * kWidth + x].data(), b.value, sizeof(b.value));
    return out;
}

struct Vertex // R4's 32-byte static stream
{
    float position[3];
    uint8_t normal[4], tangent[4], binormal[4], color[4];
    int16_t uv[2];
};
static_assert(sizeof(Vertex) == 32);

struct Scene // frame pointers refer into the scene: do not copy
{
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
    vk_game::VertexSource vertexSource{};
    vk_game::IndexSource indexSource{};
    vk_frame::LevelBuffers level{};
    std::vector<vk_frame::ForwardDraw> draws;
    vk_frame::Forward forward{};
    level_view::Atmosphere atmosphere{};
    float view[16]{}, projection[16]{};
    float time = kTime, rain = kRain, skyBlend = kSkyBlend;
    Scene() = default;
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

// rain false: the dry scene.
inline void build(Scene& s, Control control = Control::None, bool rain = true)
{
    s.vertices.clear();
    s.indices.clear();
    s.draws.clear();
    // Camera at (1, 2.5, -3), pitched down.
    const float eye[3]{1.f, 2.5f, -3.f}, c = std::cos(0.35f), sn = std::sin(0.35f);
    const float basis[3][3]{{1, 0, 0}, {0, c, sn}, {0, -sn, c}}; // right, up, forward
    std::fill(std::begin(s.view), std::end(s.view), 0.f);
    for (int a = 0; a < 3; ++a)
    {
        for (int i = 0; i < 3; ++i)
            s.view[i * 4 + a] = basis[a][i];
        s.view[12 + a] = -(eye[0] * basis[a][0] + eye[1] * basis[a][1] + eye[2] * basis[a][2]);
    }
    s.view[15] = 1.f;
    projection(s.projection);

    // Corners clockwise on screen as seen by the camera; reversed swaps that.
    const auto quad = [&](level_forward::Kind kind, const float (&corner)[4][3], std::array<uint8_t, 4> normal,
                          bool reversed) {
        const uint32_t base = static_cast<uint32_t>(s.vertices.size());
        static constexpr float uv[4][2]{{0, 0}, {2, 0}, {2, 3}, {0, 3}};
        for (int i = 0; i < 4; ++i)
        {
            Vertex v{};
            std::memcpy(v.position, corner[i], 12);
            std::memcpy(v.normal, normal.data(), 4);
            // Water's tangent frame: T = +x, B = +z after R4's swizzle.
            const uint8_t tangent[4]{128, 128, 255, 40}, binormal[4]{255, 128, 128, 90};
            std::memcpy(v.tangent, tangent, 4);
            std::memcpy(v.binormal, binormal, 4);
            const uint8_t colour[4]{static_cast<uint8_t>(40 + 20 * i), 80, static_cast<uint8_t>(160 - 20 * i), 180};
            std::memcpy(v.color, colour, 4);
            v.uv[0] = static_cast<int16_t>(uv[i][0] * 1024);
            v.uv[1] = static_cast<int16_t>(uv[i][1] * 1024);
            s.vertices.push_back(v);
        }
        const uint32_t first = static_cast<uint32_t>(s.indices.size());
        const uint16_t cw[6]{0, 1, 2, 0, 2, 3}, ccw[6]{0, 2, 1, 0, 3, 2};
        s.indices.insert(s.indices.end(), reversed ? ccw : cw, (reversed ? ccw : cw) + 6);
        vk_frame::ForwardDraw d{};
        d.level.ordinal = static_cast<uint32_t>(s.draws.size());
        d.level.stride = 32;
        d.level.baseVertex = base;
        d.level.vertexCount = 4;
        d.level.firstIndex = first;
        d.level.indexCount = 6;
        d.level.lod = -1;
        d.level.uvOffset = 28;
        d.level.image = 0;
        d.level.mode = static_cast<uint32_t>(kind);
        for (uint32_t k = 0; k < 4; ++k)
            d.water[k] = kind == level_forward::Kind::Water ? k : vk_frame::unused;
        s.draws.push_back(d);
    };
    using Kind = level_forward::Kind;
    const std::array<uint8_t, 4> up{128, 255, 128, 200};
    const float water[4][3]{{-7, 0, 14}, {6, 0, 14}, {5, 0, 0.5f}, {-4, 0, 0.5f}};
    quad(Kind::Water, water, up, false);
    const float back[4][3]{{6.5f, 0, 14}, {10, 0, 14}, {8, 0, 3}, {5.5f, 0, 3}};
    quad(Kind::Water, back, up, true); // wrong winding: not drawn
    const float solid[4][3]{{-4, 2.4f, 6}, {-1.5f, 2.4f, 6}, {-1.5f, 0.3f, 6}, {-4, 0.3f, 6}};
    std::array<uint8_t, 4> tilted{220, 190, 40, 210};
    std::array<uint8_t, 4> solidNormal = tilted;
    if (control == Control::VertexSwizzled)
        std::swap(solidNormal[0], solidNormal[2]);
    quad(Kind::Vertex, solid, solidNormal, false);
    const float silent[4][3]{{-1, 2.5f, 5}, {2, 2.5f, 5}, {2, 0.5f, 5}, {-1, 0.5f, 5}};
    quad(Kind::SelfLight, silent, up, false);
    const float light[4][3]{{-2.5f, 2.f, 5}, {1.5f, 2.f, 4}, {1.5f, 0.2f, 4}, {-2.5f, 0.2f, 5}};
    std::array<uint8_t, 4> planeNormal{245, 150, 120, 255};
    if (control == Control::PlaneUnswizzled)
        std::swap(planeNormal[0], planeNormal[2]);
    quad(Kind::LightPlane, light, planeNormal, false);

    s.vertexSource = {reinterpret_cast<const uint8_t*>(s.vertices.data()), static_cast<uint32_t>(s.vertices.size()),
        sizeof(Vertex)};
    s.indexSource = {s.indices.data(), static_cast<uint32_t>(s.indices.size())};
    s.level = {sizeof(vk_frame::LevelBuffers), 1, {{&s.vertexSource, &s.indexSource, 1, 1}, {}}};

    s.forward = {};
    s.forward.draws = s.draws.data();
    s.forward.count = static_cast<uint32_t>(s.draws.size());
    s.forward.heightFog = control == Control::HeightFogOff ? 0 : 1;
    s.forward.underground = control == Control::Underground ? 1 : 0;
    s.forward.skyRotation = 0.8f;
    const float ambient[3]{0.1f, 0.12f, 0.15f}, hemi[3]{0.3f, 0.35f, 0.45f}, sun[3]{0.3f, -0.6f, 0.742f};
    std::memcpy(s.forward.ambient, ambient, 12);
    std::memcpy(s.forward.hemi, hemi, 12);
    std::memcpy(s.forward.sunDirection, sun, 12);

    level_view::Atmosphere& a = s.atmosphere;
    a = {};
    const float sky[3]{0.33f, 0.28f, 0.2f}, fog[3]{0.55f, 0.6f, 0.7f}, sunColour[3]{0.6f, 0.5f, 0.4f};
    std::memcpy(a.sky, control == Control::SkyHemi ? hemi : sky, 12);
    std::memcpy(a.fog, fog, 12);
    std::memcpy(a.sun, sunColour, 12);
    a.fogNear = 4.f;
    a.fogFar = 40.f;

    s.time = kTime;
    s.rain = rain && control != Control::RainOff ? kRain : 0.f;
    s.skyBlend = control == Control::SkyBlendIgnored ? 0.f : kSkyBlend;
}

// ---- the expectation ----

struct F2
{
    float x, y;
};
struct F3
{
    float x, y, z;
};
inline F2 operator+(F2 a, F2 b) { return {a.x + b.x, a.y + b.y}; }
inline F2 operator-(F2 a, F2 b) { return {a.x - b.x, a.y - b.y}; }
inline F2 operator*(F2 a, float s) { return {a.x * s, a.y * s}; }
inline F3 operator+(F3 a, F3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline F3 operator-(F3 a, F3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline F3 operator*(F3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline F3 operator*(F3 a, F3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline float dot(F3 a, F3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline F3 normalize(F3 a) { return a * (1.f / std::sqrt(dot(a, a))); }
inline F3 reflect(F3 i, F3 n) { return i - n * (2.f * dot(n, i)); }
inline float saturate(float v) { return std::clamp(v, 0.f, 1.f); }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline F3 mix(F3 a, F3 b, float t) { return a + (b - a) * t; }
inline float smooth(float a, float b, float v)
{
    const float t = saturate((v - a) / (b - a));
    return t * t * (3.f - 2.f * t);
}
inline float sign(float v) { return static_cast<float>((v > 0.f) - (v < 0.f)); }
inline F3 xyz(const float* p) { return {p[0], p[1], p[2]}; }

struct Inputs
{
    Texture textures[5]{pattern(0), pattern(1), pattern(2), pattern(3), pattern(4)};
    std::vector<std::array<float, 4>> position = plane(positionBands()), accum = plane(accumBands()),
                                      scene = plane(sceneBands());
};
inline const std::array<float, 4>& point(const std::vector<std::array<float, 4>>& p, F2 uv)
{
    const int x = std::clamp(static_cast<int>(std::floor(uv.x * kWidth)), 0, static_cast<int>(kWidth) - 1);
    const int y = std::clamp(static_cast<int>(std::floor(uv.y * kHeight)), 0, static_cast<int>(kHeight) - 1);
    return p[static_cast<size_t>(y) * kWidth + x];
}
inline F3 sampleRgb(const Texture& t, F2 uv)
{
    const auto v = sample(t, uv.x, uv.y, true);
    return {v[0], v[1], v[2]};
}

struct Context
{
    const Inputs& in;
    const forward_plan::Constants c;
    bool nearCubeEdge = false;

    // m_V and m_inv_V as rotations (row vectors).
    F3 toView(F3 w) const
    {
        return {w.x * c.view[0] + w.y * c.view[4] + w.z * c.view[8], w.x * c.view[1] + w.y * c.view[5] + w.z * c.view[9],
            w.x * c.view[2] + w.y * c.view[6] + w.z * c.view[10]};
    }
    F3 toWorld(F3 v) const
    {
        return {c.view[0] * v.x + c.view[1] * v.y + c.view[2] * v.z, c.view[4] * v.x + c.view[5] * v.y + c.view[6] * v.z,
            c.view[8] * v.x + c.view[9] * v.y + c.view[10] * v.z};
    }
    F3 position(F3 w) const { return toView(w) + xyz(c.view + 12); }
    float depth(F2 uv) const { return point(in.position, uv)[2]; }
    F2 viewToUv(F3 p) const
    {
        const float w = p.z * c.projection[11];
        return {p.x * c.projection[0] / w * 0.5f + 0.5f, p.y * c.projection[5] / w * -0.5f + 0.5f};
    }
    F3 lighting(const uint8_t* colour, F3 n, float occlusion) const
    {
        const F3 rgb{colour[2] / 255.f, colour[1] / 255.f, colour[0] / 255.f};
        return rgb + xyz(c.hemi) * ((0.5f + 0.5f * n.y) * occlusion) +
            xyz(c.sunColor) * (dot(n, xyz(c.sunDirection) * -1.f) * (colour[3] / 255.f)) + xyz(c.ambient);
    }
    float fogPlane(F3 p) const { return saturate(dot(p, xyz(c.fogPlane)) + c.fogPlane[3]); }
    static float ssfxFogging(float fog, float y)
    {
        const float height = smooth(8.f, -8.f, y);
        return 1.f - saturate(fog + height * (fog * 1.3f));
    }

    F3 skyFace(uint32_t cube, F3 d) const
    {
        const float a[3]{std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)};
        const int axis = a[0] >= a[1] && a[0] >= a[2] ? 0 : a[1] >= a[2] ? 1 : 2;
        const float component = axis == 0 ? d.x : axis == 1 ? d.y : d.z;
        const auto colour = cubeColour(cube, static_cast<uint32_t>(axis * 2 + (component < 0.f)));
        return {colour[0] / 255.f, colour[1] / 255.f, colour[2] / 255.f};
    }
    F3 sky(F3 dir)
    {
        const float s = std::sin(-c.skyColor[3]), co = std::cos(-c.skyColor[3]);
        F3 d{co * dir.x + s * dir.z, dir.y, -s * dir.x + co * dir.z};
        d.y = (d.y - std::max(std::cos(d.x) * 0.65f, std::cos(d.z) * 0.65f)) * 2.1f;
        d.y -= -0.35f;
        float a[3]{std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)};
        std::sort(a, a + 3);
        // Linear cube filtering blends faces within half a texel of an edge.
        if (a[1] > a[2] * (1.f - 1.5f / kCubeEdge))
            nearCubeEdge = true;
        const F3 both = mix(skyFace(0, d), skyFace(1, d), c.ambient[3]);
        const F3 tint{saturate(c.skyColor[2] * 3.f), saturate(c.skyColor[1] * 3.f), saturate(c.skyColor[0] * 3.f)};
        return tint * both;
    }

    F3 traceRay(F3 start, F3 dir, float noise) const
    {
        const F3 end = start + dir * 150.f;
        const float zStart = start.z, zEnd = end.z;
        const F2 from = viewToUv(start), diff = viewToUv(end) - from;
        F2 step = diff * (1.f / 16.f);
        const float length = std::hypot(diff.x, diff.y);
        F2 pos = from + step * noise;
        const float originalX = step.x, startDepth = depth(from);
        F3 behind{0, 0, 0};
        const auto check = [&](float& difference, float& sceneDepth) {
            const float alpha = std::hypot(pos.x - from.x, pos.y - from.y) / length;
            const float ray = (zStart * zEnd) / mix(zEnd, zStart, alpha);
            sceneDepth = depth(pos);
            difference = ray - sceneDepth;
        };
        for (int st = 1; st <= 16; ++st)
        {
            if (pos.y < 0.f || pos.y > 1.f)
                return {0, 0, 0};
            const F2 hor = pos.x > 0.5f ? F2{1.f, -0.1f} : F2{-0.1f, 1.f};
            step.x = originalX * mix(hor.x, hor.y, saturate(pos.x * 2.f));
            float difference, sceneDepth;
            check(difference, sceneDepth);
            const bool noWeaponSky = sceneDepth > 1.3f;
            difference *= noWeaponSky ? 1.f : 0.f;
            if (difference > 0.f)
            {
                if (difference <= 3.f || startDepth + 40.f < sceneDepth)
                    return {pos.x, pos.y, sceneDepth};
                const F2 previousPos = pos, previousStep = step;
                float previousSign = -1.f;
                for (int x = 0; x < 2; ++x)
                {
                    if (sign(difference) != previousSign)
                    {
                        step = step * -0.5f;
                        previousSign = sign(difference);
                    }
                    pos = pos + step;
                    check(difference, sceneDepth);
                    if (std::fabs(difference) <= 3.f)
                        return {pos.x, pos.y, sceneDepth};
                }
                pos = previousPos;
                step = previousStep;
            }
            else
            {
                const bool keep = startDepth - 2.f < sceneDepth && noWeaponSky;
                behind = keep ? F3{pos.x, pos.y, sceneDepth} : F3{0, 0, 0};
            }
            const bool through = !noWeaponSky && sceneDepth > 0.01f && st > 16 * 0.4f;
            pos = pos + step * (1.f + (through ? 2.5f : 0.f));
        }
        return behind;
    }

    F2 ripples(F2 uv, float intensity, float surface) const
    {
        const float fade = 15.f - surface;
        if (fade < 0.f)
            return {0, 0};
        const F2 at[3]{uv, uv * 0.61f + F2{0.5f, 0.25f}, uv * 0.87f + F2{0.31f, 0.5f}};
        const float speed[3]{1.05f, 1.31f, 1.58f};
        F2 sum{0, 0};
        for (int layer = 0; layer < 3; ++layer)
        {
            const auto t = sample(in.textures[3], at[layer].x, at[layer].y, true);
            const float phase0 = t[3] + c.eyeTime[3] * speed[layer] * intensity, phase = phase0 - std::floor(phase0);
            const float frequency = std::clamp((phase - 1.f + t[0]) * 15.f, 0.f, 4.f);
            const float factor = saturate(0.7f - phase) * t[0] * std::sin(frequency * 3.141592f) *
                smooth(4.f, 0.f, frequency);
            sum = sum + F2{t[1] * 2.f - 1.f, t[2] * 2.f - 1.f} * (factor * 1.25f);
        }
        sum = sum * (fade * 0.0666f);
        return {std::clamp(sum.x, -1.f, 1.f), std::clamp(sum.y, -1.f, 1.f)};
    }
};

// Water vertex outputs, interpolated perspective-correct.
struct WaterVertex
{
    float values[22]; // tbase 2, tnorm 4, T.z.. frame 9, v2point 3, view 3, fog 1
};
struct Shaded
{
    std::array<float, 4> colour;
};

struct Water
{
    float tbase[2], tnorm[4], m1[3], m2[3], m3[3], v2point[3], viewPos[3], light[3], fog;
};
static_assert(sizeof(Water) == 25 * sizeof(float));
struct Solid
{
    float uv[2], light[3], fog, fade;
};

inline std::array<float, 4> shadeWater(Context& x, const Water& i, F2 uv, float nudge)
{
    const forward_plan::Constants& c = x.c;
    const F3 Pv = xyz(i.viewPos) * (1.f + nudge);
    const F3 n0 = sampleRgb(x.in.textures[1], {i.tnorm[0], i.tnorm[1]});
    const F3 n1 = sampleRgb(x.in.textures[1], {i.tnorm[2], i.tnorm[3]});
    F3 base = (n0 + n1) * 0.5f * 2.f - F3{1, 1, 1} + F3{0.1f, 0.1f, 0.1f};
    const F3 surface = x.toWorld(Pv);
    if (c.sunColor[3] > 0.f)
    {
        const F2 r = x.ripples({(surface.x + c.eyeTime[0]) * 0.13f, (surface.z + c.eyeTime[2]) * 0.13f},
            std::clamp(c.sunColor[3] * 1.6f, 0.65f, 1.f), x.depth(uv));
        base.x += r.x;
        base.y += r.y;
    }
    const F3 average = normalize(base);
    const F3 screenN = normalize({base.x * 0.05f, base.y * 0.05f, base.z});
    const F2 nScr{screenN.x, screenN.y};
    const F2 refraction = nScr * (Pv.z < x.depth(uv + nScr) ? 1.f : 0.f);
    const float shadows = saturate(point(x.in.accum, uv + refraction)[0] * 2000.f);
    const F3 normal = normalize({dot(xyz(i.m1), average), dot(xyz(i.m2), average), dot(xyz(i.m3), average)});
    const F3 v2point = normalize(xyz(i.v2point));
    const F3 vreflect = reflect(v2point, normal);
    const F3 eyedir = normalize(Pv);
    const F3 normalView = normalize(x.toView(normal));
    const F3 nn = normalize({base.x * 0.15f, base.y * 0.15f, base.z});
    const float noise =
        sample(x.in.textures[2], i.tbase[0] * 0.05f + nn.x, i.tbase[1] * 0.05f + nn.y, true)[2] * 1.5f *
        (1.f + nudge * 10.f);
    const F3 wreflect = reflect(eyedir, normalView);
    const float edgeFade = dot(eyedir * -1.f, wreflect) <= 0.f ? 1.f : 0.f;
    F3 hit{0, 0, 0};
    if (edgeFade > 0.02f)
        hit = x.traceRay(Pv, wreflect, noise);
    F3 reflection = x.sky(vreflect) * (c.hemi[3] != 0.f ? 0.f : 1.f);
    if (hit.x != 0.f && hit.y != 0.f)
    {
        const auto& r = point(x.in.scene, {hit.x, hit.y});
        const float fog = 1.f -
            saturate((std::sqrt(Pv.x * Pv.x + Pv.y * Pv.y + hit.z * hit.z) * c.fogParams[3] + c.fogParams[0]) * 1.4f);
        reflection = mix(reflection, {r[0], r[1], r[2]}, saturate(hit.y * 5.f * edgeFade * fog));
    }
    const float fresnel = saturate(dot(vreflect, v2point));
    const float amount = fresnel * fresnel * fresnel;
    const F3 tex = normalize({base.x * 0.2f, base.y * 0.2f, base.z});

    const float bottomZ = x.depth(uv + refraction);
    const float ndcX = uv.x * 2.f - 1.f, ndcY = 1.f - uv.y * 2.f;
    const F3 bottom = x.toWorld({bottomZ * ndcX / c.projection[0], bottomZ * ndcY / c.projection[5], bottomZ});
    const F3 worldBottom = bottom + xyz(c.eyeTime);
    const float t = c.eyeTime[3];
    const auto caustic = [&](float scale, F2 offset) {
        const F3 s = sampleRgb(x.in.textures[4], F2{worldBottom.x, worldBottom.z} * scale + offset + nScr);
        return F3{saturate(s.x - 0.1f), saturate(s.y - 0.1f), saturate(s.z - 0.1f)};
    };
    const F3 ca0 = caustic(0.19f, {t * 0.1f, 0.f}), ca1 = caustic(0.11f, {-t * 0.07f, 0.2f});
    const F3 caustics = F3{std::min(ca0.x, ca1.x), std::min(ca0.y, ca1.y), std::min(ca0.z, ca1.z)} *
        (shadows * 0.25f);
    const float waterDepth = surface.y - bottom.y;
    const float waterFog = std::exp(std::min(waterDepth, 40.f)) - 1.f;

    const auto& behind = point(x.in.scene, uv + refraction);
    const F3 ground = sampleRgb(x.in.textures[0],
                          {(surface.x + c.eyeTime[0]) * 0.1f + tex.x, (surface.z + c.eyeTime[2]) * 0.1f + tex.y}) *
        xyz(i.light);
    const F3 turbidity = mix(ground, {behind[0], behind[1], behind[2]}, smooth(2.f, -3.f, waterFog));
    F3 acc = mix(turbidity, reflection, amount * 0.5f);
    acc = acc + caustics * (smooth(2.5f, 0.f, waterFog) * saturate(waterFog * 3.f));
    const F3 flat = normalize({normal.x, normal.y * 0.2f, normal.z});
    const float specular = std::pow(std::fabs(dot(normalize(v2point + xyz(c.sunDirection)), flat)), 512.f) * 6.f;
    acc = acc + xyz(c.sunColor) * (specular * shadows);
    const float fogging = c.sunDirection[3] != 0.f ? Context::ssfxFogging(1.f - i.fog, surface.y) : i.fog;
    acc = mix(xyz(c.fogColor), acc, fogging);
    const float border = smooth(0.f, 0.1f, waterDepth);
    return {acc.x, acc.y, acc.z, fogging * fogging * border};
}

struct Image
{
    std::vector<std::array<float, 4>> colour;
    std::vector<uint8_t> scored;
    size_t covered = 0, unscored = 0, water = 0, vertex = 0, plane = 0;
};

struct Tolerance
{
    double edgePx = 0, absolute = 0, relative = 0, maxUnscored = 0, minControlPixels = 0;
};
inline bool load(const std::string& path, Tolerance& out)
{
    return raster_fixture::load(path,
        {{"edge_px", &out.edgePx}, {"absolute", &out.absolute}, {"relative", &out.relative},
            {"max_unscored", &out.maxUnscored}, {"min_control_pixels", &out.minControlPixels}});
}
inline bool same(const float* a, const float* b, const Tolerance& t)
{
    for (int c = 0; c < 4; ++c)
        if (!(std::fabs(a[c] - b[c]) <= t.absolute + t.relative * std::fabs(b[c])))
            return false;
    return true;
}

// The expectation for one scene. Pixels within edge_px of a triangle edge, and
// pixels whose value depends on a rounding (the ray march, cube face edges: a
// nudged evaluation differs), are not scored.
inline Image expected(const Scene& s, const Tolerance& tolerance)
{
    const Inputs inputs;
    Context x{inputs, forward_plan::constants(s.forward, s.atmosphere, s.view, s.projection, s.time, s.rain,
        s.skyBlend, kWidth, kHeight)};
    Image out;
    out.colour.assign(kPixels, {kColor[0], kColor[1], kColor[2], kColor[3]});
    out.scored.assign(kPixels, 1);
    std::vector<uint8_t> covered(kPixels);
    for (uint32_t i = 0; i < s.forward.count; ++i)
    {
        const vk_frame::LevelDraw& d = s.draws[i].level;
        const auto kind = static_cast<level_forward::Kind>(d.mode);
        Water water[4]{};
        Solid solid[4]{};
        F3 view[4];
        for (int k = 0; k < 4; ++k)
        {
            const Vertex& v = s.vertices[d.baseVertex + k];
            F3 p = xyz(v.position);
            const F2 uv{(v.uv[0] + v.tangent[3] / 255.f) / 1024.f, (v.uv[1] + v.binormal[3] / 255.f) / 1024.f};
            const auto unpack = [](uint8_t b) { return 2.f * (b / 255.f) - 1.f; };
            const float occlusion = v.normal[3] / 255.f;
            if (kind == level_forward::Kind::Water)
            {
                const F3 original = p;
                p.y += std::sin(x.c.eyeTime[3] + dot(p, F3{0.11f, 0.13f, 0.07f} * 25.f)) * (1.f / 60.f);
                const F3 n{unpack(v.normal[2]), unpack(v.normal[1]), unpack(v.normal[0])};
                const F3 t{unpack(v.tangent[2]), unpack(v.tangent[1]), unpack(v.tangent[0])};
                const F3 b{unpack(v.binormal[2]), unpack(v.binormal[1]), unpack(v.binormal[0])};
                const auto move = [&](F2 base, float amp) {
                    const float angle = x.c.eyeTime[3] / 10.f + (p.x * 0.2111f + p.z * 0.2333f) * amp;
                    return base + F2{std::sin(angle), std::cos(angle)} * amp;
                };
                const F2 t0 = move(uv, 0.15f), t1 = move(uv * 1.1f, 0.55f);
                const F3 light = x.lighting(v.color, n, occlusion), v2point = p - xyz(x.c.eyeTime), pv = x.position(p);
                water[k] = {{uv.x, uv.y}, {t0.x, t0.y, t1.x, t1.y}, {t.x, b.x, n.x}, {t.y, b.y, n.y},
                    {t.z, b.z, n.z}, {v2point.x, v2point.y, v2point.z}, {pv.x, pv.y, pv.z}, {light.x, light.y, light.z},
                    x.fogPlane(original)};
            }
            else
            {
                const F3 raw{unpack(v.normal[0]), unpack(v.normal[1]), unpack(v.normal[2])};
                const F3 light = x.lighting(v.color, raw, occlusion);
                float fog = x.fogPlane(p);
                if (x.c.sunDirection[3] != 0.f)
                    fog = Context::ssfxFogging(1.f - fog, p.y);
                const float fade = std::fabs(dot(normalize(p - xyz(x.c.eyeTime)), normalize({raw.z, raw.y, raw.x})));
                solid[k] = {{uv.x, uv.y}, {light.x, light.y, light.z}, fog, fade};
            }
            view[k] = x.position(p);
        }
        if (kind == level_forward::Kind::SelfLight)
            continue;
        for (int tri = 0; tri < 2; ++tri)
        {
            const uint16_t* index = &s.indices[d.firstIndex + tri * 3];
            Point corner[3];
            for (int k = 0; k < 3; ++k)
                corner[k] = {view[index[k]].x, view[index[k]].y, view[index[k]].z, k == 0 ? 1.f : 0.f,
                    k == 1 ? 1.f : 0.f};
            triangle(corner, true, tolerance.edgePx, out.scored, [&](size_t at, float ndc, float b0, float b1) {
                const uint32_t px = static_cast<uint32_t>(at % kWidth), py = static_cast<uint32_t>(at / kWidth);
                if (ndc > (kOccluder.contains(px, py) ? kOccluderDepth : 1.f))
                    return;
                const float b2 = 1.f - b0 - b1;
                const auto blend = [&](auto& target, const auto& values) {
                    float* result = reinterpret_cast<float*>(&target);
                    const float* v0 = reinterpret_cast<const float*>(&values[index[0]]);
                    const float* v1 = reinterpret_cast<const float*>(&values[index[1]]);
                    const float* v2 = reinterpret_cast<const float*>(&values[index[2]]);
                    for (size_t k = 0; k < sizeof(target) / sizeof(float); ++k)
                        result[k] = b0 * v0[k] + b1 * v1[k] + b2 * v2[k];
                };
                const F2 uv{(px + 0.5f) / kWidth, (py + 0.5f) / kHeight};
                std::array<float, 4> source{};
                if (kind == level_forward::Kind::Water)
                {
                    Water in;
                    blend(in, water);
                    x.nearCubeEdge = false;
                    source = shadeWater(x, in, uv, 0.f);
                    bool stable = !x.nearCubeEdge;
                    for (const float nudge : {-3e-5f, 3e-5f})
                        stable &= same(shadeWater(x, in, uv, nudge).data(), source.data(), tolerance);
                    if (!stable)
                        out.scored[at] = 0;
                    ++out.water;
                }
                else
                {
                    Solid in;
                    blend(in, solid);
                    const auto base = sample(inputs.textures[0], in.uv[0], in.uv[1], true);
                    if (kind == level_forward::Kind::Vertex)
                    {
                        const F3 lit = F3{base[0], base[1], base[2]} * xyz(in.light) * 2.f;
                        const F3 rgb = mix(xyz(x.c.fogColor), lit, in.fog);
                        source = {rgb.x, rgb.y, rgb.z, base[3] * in.fog * in.fog};
                        ++out.vertex;
                    }
                    else
                    {
                        source = {base[0], base[1], base[2], base[3] * in.fade};
                        ++out.plane;
                    }
                }
                const float a = source[3];
                const float keep = kind == level_forward::Kind::LightPlane ? 1.f : 1.f - a;
                for (int k = 0; k < 4; ++k)
                    out.colour[at][k] = source[k] * a + out.colour[at][k] * keep;
                covered[at] = 1;
            });
        }
    }
    for (size_t at = 0; at < kPixels; ++at)
    {
        out.covered += covered[at];
        out.unscored += covered[at] && !out.scored[at];
    }
    return out;
}

// Scored pixels of actual that are not the expectation.
inline uint32_t differing(const Image& want, const std::vector<std::array<float, 4>>& actual, const Tolerance& t)
{
    uint32_t count = 0;
    for (size_t at = 0; at < kPixels; ++at)
        count += want.scored[at] && !same(actual[at].data(), want.colour[at].data(), t);
    return count;
}
}
