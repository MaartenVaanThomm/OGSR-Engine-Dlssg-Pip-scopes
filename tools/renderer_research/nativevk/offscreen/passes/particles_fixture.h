#pragma once
// Particle pass: synthetic fixture, CPU expected values and tolerances.
// Stated before the first scored run; std and vk_frame.h only, no GPU.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
//
// Formulas and state (R4, with the DX12 host at d1c6ee9f0 where R4 has no
// portable form):
//   vertex    particle.vs: fog = saturate(dot(world, fog_plane)); soft depth uses
//             clip z, not ndc depth. Colour is D3DCOLOR.
//   pixel     particle.ps: colour = vertex * base; contrast(saturate(1.3 * (
//             positionZ - clipZ - 0.1)), 2) scales rgba; spaceDepth < -0.2 counts
//             as sky; clip(a - 0.01/255); a *= fog^2. No linearisation: R4
//             blends gamma encoded values (the d1c6ee9f0 PSMain does linearise).
//   distort   particle_distort.ps: rgb = base.rgb, a = base.a * dot(c.rgb, 0.33)
//             * fog^2, no soft depth.
//   blend     Blender_Particle.cpp:93-97: add ONE/ONE, alpha-add SRCALPHA/ONE,
//             alpha SRCALPHA/INVSRCALPHA. Depth test on, no write.
//   targets   scene RGBA16F (r4_rendertarget.cpp:237), distortion mask RGBA8
//             (:241) cleared to 127,127,0,127
//             (r4_rendertarget_phase_combine.cpp:212). Scene write mask RGB, mask
//             RGBA (r5_native_particles.h createPso, createDistortionPso).
//   indices   0,1,2,3,2,1 per quad (R_Backend.cpp:26-40).
//   cull      none without dfCulling (ParticleEffect.cpp:563), so quads wound
//             counter-clockwise (tiles 0, 1, 2, 13) are drawn like the others.
//
// Tolerances
//   colour 0.002 absolute per channel. The target is RGBA16F: one ulp in [1, 2)
//     is 0.001 and a pixel takes at most two blends. Inputs are constant over
//     each quad, so interpolation and filtering add nothing measurable. The
//     smallest planted fault difference is 0.0031 (linearised, alpha_soft_low),
//     where the RGBA16F rounding error is below 0.0003.
//   mask 1 step of 255: UNORM conversion and fixed-point blending may round
//     either way.
//   pixels no particle reaches (clear, discarded, occluded): exact.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "../../../../../ogsr_engine/Include/vk_frame.h"

namespace particles_fixture
{
constexpr uint32_t kSize = 64, kTile = 16, kTiles = 16;
constexpr float kColourTolerance = 0.002f;
constexpr int kMaskTolerance = 1;
constexpr float kNear = 1.f, kFar = 101.f, kQ = kFar / (kFar - kNear);
constexpr float kDepth = 5.f;                  // view z of every quad
constexpr float kClipZ = kDepth * kQ - kNear * kQ; // 4.04
constexpr float kFogPlane[4]{0.f, 0.f, -0.1f, 1.25f}; // fog 0.75 at kDepth
constexpr float kViewProjection[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, kQ, 1, 0, 0, -kNear * kQ, 0};
constexpr float kSceneClear[4]{0.25f, 0.5f, 0.75f, 1.f};
constexpr uint8_t kMaskClear[4]{127, 127, 0, 127};

// Depth attachment value of an opaque wall at view z.
constexpr float wallDepth(float z) { return (z * kQ - kNear * kQ) / z; }
// Position-buffer z whose soft factor saturate(1.3 * spaceDepth) is f.
constexpr float softZ(float f) { return kClipZ + 0.1f + f / 1.3f; }

enum Texture : uint32_t { Solid, ZeroAlpha, TwoTexel, Distort, TextureCount };
struct Texels { uint32_t width, height; std::vector<uint8_t> rgba; };
inline std::array<Texels, TextureCount> textures()
{
    const auto solid = [](uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        Texels t{4, 4, {}};
        for (int i = 0; i < 16; ++i)
            t.rgba.insert(t.rgba.end(), {r, g, b, a});
        return t;
    };
    return {solid(204, 102, 51, 153), solid(204, 102, 51, 0), Texels{2, 1, {255, 0, 0, 255, 0, 255, 0, 255}},
        solid(200, 50, 100, 153)};
}

constexpr uint32_t kColourA = 0xCCFF8040u; // a .8, r 1, g 128/255, b 64/255
constexpr uint32_t kColourB = 0x660080FFu; // a .4, r 0, g 128/255, b 1
constexpr uint32_t kWhite = 0xFFFFFFFFu;

struct Sprite
{
    uint32_t tile;
    level_particles::Phase phase;
    level_particles::Blend blend;
    uint32_t texture, colour;
    float u;
    bool reversed = false; // wound counter-clockwise, D3D's back face
};
struct Tile
{
    const char* name;
    float positionZ; // position buffer z; 0 is sky
    float wallZ;
};
using level_particles::Blend;
using level_particles::Phase;

inline constexpr Tile kTileCases[kTiles]{{"add_far", 10, 10}, {"alphaadd_far", 10, 10}, {"alpha_far", 10, 10},
    {"alpha_sky", 0, 10}, {"alpha_soft_low", softZ(.25f), 10}, {"alpha_soft_high", softZ(.75f), 10},
    {"alpha_soft_cut", kClipZ, 10}, {"add_soft_low", softZ(.25f), 10}, {"alpha_occluded", 10, 3},
    {"alpha_stack", 10, 10}, {"add_then_alpha", 10, 10}, {"add_zero_alpha", 10, 10}, {"add_wrap", 10, 10},
    {"distort_only", 10, 10}, {"distort_occluded", 10, 3}, {"alpha_and_distort", 10, 10}};

// Submission order is list order within each phase.
inline constexpr Sprite kSprites[]{
    {0, Phase::Additive, Blend::Add, Solid, kColourA, .5f, true},
    {1, Phase::Additive, Blend::AlphaAdd, Solid, kColourA, .5f, true},
    {7, Phase::Additive, Blend::Add, Solid, kColourA, .5f},
    {10, Phase::Additive, Blend::Add, Solid, kColourA, .5f},
    {11, Phase::Additive, Blend::Add, ZeroAlpha, kColourA, .5f},
    {12, Phase::Additive, Blend::Add, TwoTexel, kWhite, 1.25f}, // wrap: texel 0, clamp would give texel 1
    {2, Phase::Sorted, Blend::Alpha, Solid, kColourA, .5f, true},
    {3, Phase::Sorted, Blend::Alpha, Solid, kColourA, .5f},
    {4, Phase::Sorted, Blend::Alpha, Solid, kColourA, .5f},
    {5, Phase::Sorted, Blend::Alpha, Solid, kColourA, .5f},
    {6, Phase::Sorted, Blend::Alpha, Solid, kColourA, .5f},
    {8, Phase::Sorted, Blend::Alpha, Solid, kColourA, .5f},
    {9, Phase::Sorted, Blend::Alpha, Solid, kColourA, .5f},
    {9, Phase::Sorted, Blend::Alpha, Solid, kColourB, .5f},
    {10, Phase::Sorted, Blend::Alpha, Solid, kColourB, .5f},
    {15, Phase::Sorted, Blend::Alpha, Solid, kColourA, .5f},
    {13, Phase::Distortion, Blend::Alpha, Distort, kColourA, .5f, true},
    {14, Phase::Distortion, Blend::Alpha, Distort, kColourA, .5f},
    {15, Phase::Distortion, Blend::Alpha, Distort, kColourA, .5f}};

// The Blended section plus what it borrows. Images are Frame::images.
struct Scene
{
    std::vector<std::vector<level_particles::Vertex>> vertices;
    std::array<Texels, TextureCount> texels = textures();
    std::vector<vk_game::DeferredModelImage> images;
    std::vector<vk_frame::ParticleDraw> particles;
    std::vector<vk_frame::PassItem> additive, sorted, distort;
    vk_frame::Blended blended{};

    Scene()
    {
        static constexpr const char* names[TextureCount]{"solid", "zero_alpha", "two_texel", "distort"};
        for (uint32_t i = 0; i < TextureCount; ++i)
        {
            const Texels& t = texels[i];
            images.push_back({names[i], static_cast<uint32_t>(std::char_traits<char>::length(names[i])), t.width,
                t.height, 1, static_cast<uint32_t>(level_texture::Format::RGBA8),
                level_model_surface::hashBytes(t.rgba.data(), t.rgba.size()), t.rgba.data(),
                static_cast<uint32_t>(t.rgba.size())});
        }
        for (const Sprite& s : kSprites)
        {
            const float x0 = (static_cast<float>(s.tile % 4) * .5f - 1.f) * kDepth, x1 = x0 + .5f * kDepth;
            const float y1 = (1.f - static_cast<float>(s.tile / 4) * .5f) * kDepth, y0 = y1 - .5f * kDepth;
            vertices.push_back({{{x0, y0, kDepth}, s.colour, {s.u, .5f}}, {{x0, y1, kDepth}, s.colour, {s.u, .5f}},
                {{x1, y0, kDepth}, s.colour, {s.u, .5f}}, {{x1, y1, kDepth}, s.colour, {s.u, .5f}}});
            if (s.reversed)
                std::swap(vertices.back()[1], vertices.back()[2]);
            auto& list = s.phase == Phase::Additive ? additive : s.phase == Phase::Sorted ? sorted : distort;
            const uint32_t ordinal = static_cast<uint32_t>(list.size());
            list.push_back({ordinal, static_cast<uint32_t>(vk_frame::ItemKind::Particle),
                static_cast<uint32_t>(particles.size())});
            particles.push_back({vertices.back().data(), 4, s.texture, static_cast<uint32_t>(s.phase),
                static_cast<uint32_t>(s.blend), ordinal, 0});
        }
        blended.particles = particles.data();
        blended.particleCount = static_cast<uint32_t>(particles.size());
        blended.additive = {additive.data(), static_cast<uint32_t>(additive.size()), 0};
        blended.sorted = {sorted.data(), static_cast<uint32_t>(sorted.size()), 0};
        blended.distort = {distort.data(), static_cast<uint32_t>(distort.size()), 0};
        std::copy(std::begin(kFogPlane), std::end(kFogPlane), blended.fogPlane);
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

// kSize * kSize texels of (100, -100, z, 1): only z may be read.
inline std::vector<float> positionImage(bool allSky = false)
{
    std::vector<float> out;
    for (uint32_t y = 0; y < kSize; ++y)
        for (uint32_t x = 0; x < kSize; ++x)
            out.insert(out.end(), {100.f, -100.f, allSky ? 0.f : kTileCases[y / kTile * 4 + x / kTile].positionZ, 1.f});
    return out;
}

// Planted faults. Each is applied through inputs or the shader module, never
// by changing the drawing code.
enum class Fault
{
    None,
    Linearised,     // the d1c6ee9f0 PSMain: rgb = pow(rgb, 2.2)
    SortedReversed, // Blended::sorted walked backwards
    NoFog,          // fog plane 0,0,0,1
    NoSoft,         // position buffer all sky
    CullBack        // Raster::cull back: the reversed quads vanish, the rest stay
};

struct Pixel
{
    std::array<float, 4> scene{kSceneClear[0], kSceneClear[1], kSceneClear[2], kSceneClear[3]};
    std::array<int, 4> mask{kMaskClear[0], kMaskClear[1], kMaskClear[2], kMaskClear[3]};
    bool sceneDrawn = false, maskDrawn = false; // false: compare exactly
};

inline Pixel expected(uint32_t tile, Fault fault = Fault::None)
{
    const Tile& c = kTileCases[tile];
    Pixel out;
    std::array<double, 4> mask{};
    for (int i = 0; i < 4; ++i)
        mask[i] = kMaskClear[i] / 255.0;
    std::vector<Sprite> order;
    for (const Phase phase : {Phase::Additive, Phase::Sorted, Phase::Distortion})
    {
        const size_t first = order.size();
        for (const Sprite& s : kSprites)
            if (s.tile == tile && s.phase == phase)
                order.push_back(s);
        if (phase == Phase::Sorted && fault == Fault::SortedReversed)
            std::reverse(order.begin() + first, order.end());
    }
    if (c.wallZ < kDepth)
        return out;
    const auto texels = textures();
    const double fog = fault == Fault::NoFog ? 1.0 : std::clamp(kFogPlane[2] * kDepth + kFogPlane[3], 0.f, 1.f);
    for (const Sprite& s : order)
    {
        if (s.reversed && fault == Fault::CullBack)
            continue;
        const Texels& t = texels[s.texture];
        const size_t texel = t.width == 2 && std::fmod(s.u, 1.f) >= .5f ? 4 : 0;
        const double colour[4]{((s.colour >> 16) & 255) / 255.0, ((s.colour >> 8) & 255) / 255.0,
            (s.colour & 255) / 255.0, (s.colour >> 24) / 255.0};
        double base[4];
        for (int i = 0; i < 4; ++i)
            base[i] = t.rgba[texel + i] / 255.0;
        if (s.phase == Phase::Distortion)
        {
            const double a = base[3] * (colour[0] + colour[1] + colour[2]) * 0.33 * fog * fog;
            const double source[4]{base[0], base[1], base[2], a};
            for (int i = 0; i < 4; ++i)
                mask[i] = source[i] * a + mask[i] * (1 - a);
            out.maskDrawn = true;
            continue;
        }
        double source[4];
        for (int i = 0; i < 4; ++i)
            source[i] = base[i] * colour[i];
        const double positionZ = fault == Fault::NoSoft ? 0.0 : c.positionZ;
        double depth = positionZ - kClipZ - 0.1;
        if (depth < -0.2)
            depth = 100000;
        const double f = std::clamp(depth * 1.3, 0.0, 1.0);
        const double k = f <= .5 ? 2 * f * f : 1 - 2 * (1 - f) * (1 - f);
        for (double& v : source)
            v *= k;
        if (source[3] - 0.01 / 255.0 < 0)
            continue;
        source[3] *= fog * fog;
        if (fault == Fault::Linearised)
            for (int i = 0; i < 3; ++i)
                source[i] = std::pow(std::max(source[i], 0.0), 2.2);
        const double sourceFactor = s.blend == Blend::Add ? 1.0 : source[3];
        const double destFactor = s.blend == Blend::Alpha ? 1.0 - source[3] : 1.0;
        for (int i = 0; i < 3; ++i)
            out.scene[i] = static_cast<float>(source[i] * sourceFactor + out.scene[i] * destFactor);
        out.sceneDrawn = true;
    }
    if (out.maskDrawn)
        for (int i = 0; i < 4; ++i)
            out.mask[i] = static_cast<int>(std::lround(mask[i] * 255));
    return out;
}

// Readback is kSize * kSize RGBA, row 0 at the top (D3D NDC +y).
inline bool sceneMatches(const Pixel& want, const float* got)
{
    for (int i = 0; i < 4; ++i)
        if (want.sceneDrawn ? !(std::abs(got[i] - want.scene[i]) <= kColourTolerance) : got[i] != want.scene[i])
            return false;
    return true;
}
inline bool maskMatches(const Pixel& want, const uint8_t* got)
{
    for (int i = 0; i < 4; ++i)
        if (std::abs(got[i] - want.mask[i]) > (want.maskDrawn ? kMaskTolerance : 0))
            return false;
    return true;
}
}
