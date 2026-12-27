#pragma once
// Glass pass (ABI 13 Blended::transparent, families 1..6): synthetic fixture,
// CPU expected values and tolerances. Stated before the first scored run.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
//
// Formulas (R4 shaders in gamedata/shaders/r3; the pinned
// level_transparent_shader.h is their port):
//   1 planes      model_def_lplanes.vs, base_lplanes.ps: a = base.a * fade,
//                 fade = |dot(normalize(view pos), normalize(view normal))|.
//   2 environment model_env_lq.vs/.ps: light from the normal (0,1,0), colour
//                 light * lerp(env, base, base.a) * 2, lerped from the fog
//                 colour by fog, a = base.a * fog^2.
//   3 diffuse     model_def_lq.vs/.ps: as 2 with the real normal, no env.
//   4 collimator  models_collimsight.ps: as 1 with m_affects = 0.
//   5 lightmap    lmape.vs/.ps.
//   6 glass       model_distort4glass.vs, particle_distort.ps, into the mask:
//                 a = base.a * 0.9 * fade * 0.33 * 3 * fog^2. fog is taken from the
//                 position before the world transform (calc_fogging(v.P);
//                 level_transparent_shader.h:231).
//   blend         families 1, 4 SRCALPHA/ONE (models_collimsight.s,
//                 models_lightplanes.s); 2, 5, 6 SRCALPHA/INVSRCALPHA
//                 (models_transparent.s, "Blender_Lm(EbB).cpp":73); 3 the same
//                 (as d1c6ee9f0). Depth LESS_EQUAL, no write (zb(true,false)).
//                 Gamma encoded throughout: DX12's linear blend step is not
//                 here and is open.
//   cull          back faces, front clockwise: CULL_CCW for the sorted and the
//                 distortion draws (r4_rendertarget_phase_combine.cpp:191,214),
//                 dx10StateUtils.cpp:119-120.
//   targets       scene RGBA16F, mask RGBA8 cleared to 127,127,0,127.
//
// Tolerances
//   colour 0.002 per channel (RGBA16F, at most two blends, values below 2).
//   mask 1 step of 255.
//   pixels no draw reaches (clear, culled, occluded): exact.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../../../../ogsr_engine/Include/vk_frame.h"

namespace glass_fixture
{
constexpr uint32_t kSize = 64, kTile = 16, kTiles = 16;
constexpr float kColourTolerance = 0.002f;
constexpr int kMaskTolerance = 1;
constexpr float kNear = 1.f, kFar = 101.f, kQ = kFar / (kFar - kNear), kDepth = 5.f, kScale = 4.f;
constexpr float kViewProjection[16]{kScale, 0, 0, 0, 0, kScale, 0, 0, 0, 0, kQ, 1, 0, 0, -kNear * kQ, 0};
constexpr float kIdentity[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
constexpr float kSceneClear[4]{0.25f, 0.5f, 0.75f, 1.f};
constexpr uint8_t kMaskClear[4]{127, 127, 0, 127};
constexpr float kAmbient[3]{.1f, .15f, .2f}, kHemi[3]{.3f, .2f, .1f}, kSunColour[3]{.5f, .4f, .3f},
    kFogColour[3]{.6f, .5f, .4f}, kSunDirection[3]{0.f, -.6f, .8f}, kFogPlane[4]{0.f, 0.f, -.1f, 1.25f};
constexpr float kHemiWeight = .5f, kSunWeight = .8f;
constexpr float kBoneShift[3]{.25f, -.5f, 0.f}; // bone 1 translates by this
constexpr float kWorldShift[3]{.5f, .25f, 0.f}; // tile 12's world translation
constexpr float kPushZ = 2.f; // tile 15's world translation along z: model z 3, fog .95

constexpr float wallDepth(float z) { return (z * kQ - kNear * kQ) / z; }

enum Image : uint32_t { BaseHalf, BaseQuarter, BaseClear, GlassMap, ImageCount }; // Frame::images
enum LevelImage : uint32_t { LevelBase, LevelHemi, LevelLight, LevelImageCount };
using Texel = std::array<uint8_t, 4>;
constexpr Texel kImages[ImageCount]{{204, 102, 51, 153}, {204, 102, 51, 64}, {204, 102, 51, 0}, {200, 50, 100, 153}};
constexpr Texel kLevelImages[LevelImageCount]{{204, 102, 51, 153}, {60, 120, 180, 255}, {30, 60, 90, 128}};
// +X -X +Y -Y +Z -Z
constexpr Texel kCubeFaces[6]{{250, 0, 0, 255}, {0, 250, 0, 255}, {40, 80, 200, 255}, {200, 200, 0, 255},
    {0, 200, 200, 255}, {120, 30, 180, 255}};
constexpr uint32_t kCubeEdge = 2;

enum class Normal : uint32_t { Camera, Tilted }; // (0,0,-1) and (0,.6,-.8)

struct Tile
{
    const char* name;
    uint32_t family; // level_transparent::Family, 0: no draw
    uint32_t image;  // Frame::images
    Normal normal = Normal::Camera;
    bool skinned = false, reversed = false, moved = false;
    float wallZ = 10.f;
    float pushZ = 0.f;
};
inline constexpr Tile kTileCases[kTiles]{
    {"planes", 1, BaseHalf},
    {"planes_skinned", 1, BaseHalf, Normal::Camera, true},
    {"environment", 2, BaseQuarter},
    {"diffuse", 3, BaseHalf, Normal::Tilted},
    {"collimator", 4, BaseHalf, Normal::Camera, true},
    {"lightmap", 5, 0},
    {"planes_back", 1, BaseHalf, Normal::Camera, false, true},
    {"glass", 6, GlassMap},
    {"glass_skinned", 6, GlassMap, Normal::Camera, true},
    {"glass_back", 6, GlassMap, Normal::Camera, false, true},
    {"stack", 1, BaseHalf}, // planes, then diffuse on top (kStackSecond)
    {"occluded", 2, BaseHalf, Normal::Camera, false, false, false, 3.f},
    {"world_moved", 3, BaseHalf, Normal::Tilted, false, false, true},
    {"diffuse_back", 3, BaseHalf, Normal::Tilted, false, true},
    {"environment_clear", 2, BaseClear},
    {"glass_world", 6, GlassMap, Normal::Camera, false, false, false, 10.f, kPushZ}};
inline constexpr Tile kStackSecond{"stack_top", 3, BaseHalf, Normal::Tilted};
constexpr uint32_t kStackTile = 10;

// Corners in quad order BL, TL, BR, TR; reversed quads swap TL and BR.
inline std::array<std::array<float, 3>, 4> corners(uint32_t tile, bool reversed)
{
    const float x0 = (static_cast<float>(tile % 4) * .5f - 1.f) * kDepth / kScale, x1 = x0 + .5f * kDepth / kScale;
    const float y1 = (1.f - static_cast<float>(tile / 4) * .5f) * kDepth / kScale, y0 = y1 - .5f * kDepth / kScale;
    std::array<std::array<float, 3>, 4> out{{{x0, y0, kDepth}, {x0, y1, kDepth}, {x1, y0, kDepth}, {x1, y1, kDepth}}};
    if (reversed)
        std::swap(out[1], out[2]);
    return out;
}
inline std::array<float, 3> normalOf(Normal n)
{
    return n == Normal::Camera ? std::array<float, 3>{0, 0, -1} : std::array<float, 3>{0, .6f, -.8f};
}

struct ModelVertex // level_shadow_model::Vertex
{
    float position[3], uv[2];
    uint16_t joints[4];
    float weights[4];
};
static_assert(sizeof(ModelVertex) == 44);
struct LevelVertex // family 5, stride 32
{
    float position[3];
    uint8_t normal[4], tangent[4], binormal[4];
    int16_t uv0[2], uv1[2];
};
static_assert(sizeof(LevelVertex) == 32);

// The frame and everything it borrows. Images, cubes and level texels are
// uploaded by the pass harness.
struct Scene
{
    struct Geometry
    {
        std::array<ModelVertex, 4> vertices;
        std::array<std::array<float, 3>, 4> normals;
    };
    std::vector<Geometry> geometry;
    uint16_t indices[6]{0, 1, 2, 3, 2, 1};
    float palette[24]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, // bone 0
        1, 0, 0, kBoneShift[0], 0, 1, 0, kBoneShift[1], 0, 0, 1, kBoneShift[2]};
    std::array<LevelVertex, 4> levelVertices{};
    std::vector<vk_frame::Mesh> meshes;
    std::vector<vk_frame::TransparentDraw> draws;
    std::vector<vk_frame::PassItem> sorted, distort;
    vk_game::VertexSource vertexSource{};
    vk_game::IndexSource indexSource{};
    vk_frame::LevelBuffers level{};
    level_view::Atmosphere atmosphere{};
    vk_game::FlatScene flat{};
    vk_game::DeferredPacket deferred{};
    vk_frame::Forward forward{};
    vk_frame::Blended blended{};
    vk_frame::View view{};
    vk_frame::Frame frame{};

    const bool worldFog;  // the planted world-space-fog fault
    // The mip_bias case: UVs run 0..1 over each quad, so the texture gradient is not
    // zero (with constant UVs the LOD is minus infinity and no bias moves it).
    const bool varyingUv;

    explicit Scene(bool worldFog = false, bool varyingUv = false) : worldFog(worldFog), varyingUv(varyingUv)
    {
        geometry.reserve(kTiles + 1);
        for (uint32_t t = 0; t < kTiles; ++t)
        {
            add(t, kTileCases[t]);
            if (t == kStackTile)
                add(t, kStackSecond);
        }
        vertexSource = {reinterpret_cast<const uint8_t*>(levelVertices.data()), 4, sizeof(LevelVertex)};
        indexSource = {indices, 6};
        level.bytes = sizeof(level);
        level.worldGeneration = 1;
        level.sets[0] = {&vertexSource, &indexSource, 1, 1};
        std::copy(std::begin(kFogColour), std::end(kFogColour), atmosphere.fog);
        flat.vp = kViewProjection;
        flat.atmosphere = &atmosphere;
        std::copy(std::begin(kIdentity), std::end(kIdentity), deferred.view);
        std::copy(std::begin(kSunColour), std::end(kSunColour), deferred.directSun);
        std::copy(std::begin(kAmbient), std::end(kAmbient), forward.ambient);
        std::copy(std::begin(kHemi), std::end(kHemi), forward.hemi);
        std::copy(std::begin(kSunDirection), std::end(kSunDirection), forward.sunDirection);
        blended.transparent = draws.data();
        blended.transparentCount = static_cast<uint32_t>(draws.size());
        blended.sorted = {sorted.data(), static_cast<uint32_t>(sorted.size()), 0};
        blended.distort = {distort.data(), static_cast<uint32_t>(distort.size()), 0};
        std::copy(std::begin(kFogPlane), std::end(kFogPlane), blended.fogPlane);
        view.scene = &flat;
        view.deferred = &deferred;
        view.forward = &forward;
        // No wallmarks section: the pass must not need one.
        view.blended = &blended;
        frame.views = &view;
        frame.viewCount = 1;
        frame.meshes = meshes.data();
        frame.meshCount = static_cast<uint32_t>(meshes.size());
        frame.imageCount = ImageCount;
        frame.cubeCount = 1;
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

private:
    void add(uint32_t tile, const Tile& c)
    {
        if (!c.family)
            return;
        const bool glass = c.family == 6;
        auto& list = glass ? distort : sorted;
        const uint32_t ordinal = static_cast<uint32_t>(list.size());
        list.push_back({ordinal, static_cast<uint32_t>(vk_frame::ItemKind::Transparent),
            static_cast<uint32_t>(draws.size())});
        vk_frame::TransparentDraw d{};
        d.family = c.family;
        d.state = c.family == 1 || c.family == 4 ? 3u : 1u;
        d.normals = d.image = d.cube = vk_frame::unused;
        const auto at = corners(tile, c.reversed);
        if (c.family == 5)
        {
            const auto unit = [](float v) { return static_cast<uint8_t>(std::lround((v + 1.f) * 127.5f)); };
            const auto n = normalOf(c.normal);
            for (int i = 0; i < 4; ++i)
                levelVertices[i] = {{at[i][0], at[i][1], at[i][2]}, {unit(n[0]), unit(n[1]), unit(n[2]), 255},
                    {128, 128, 128, 0}, {128, 128, 128, 0}, {512, 512}, {16384, 16384}};
            if (varyingUv)
                for (int i = 0; i < 4; ++i)
                {
                    LevelVertex& v = levelVertices[i];
                    v.uv0[0] = i < 2 ? 0 : 1024;
                    v.uv0[1] = i % 2 ? 0 : 1024;
                    v.uv1[0] = i < 2 ? 0 : 32767;
                    v.uv1[1] = i % 2 ? 0 : 32767;
                }
            d.level.ordinal = ordinal;
            d.level.set = 0;
            d.level.stride = 32;
            d.level.vertexCount = 4;
            d.level.indexCount = 6;
            d.level.image = LevelBase;
            d.hemiImage = LevelHemi;
            d.lightImage = LevelLight;
            draws.push_back(d);
            return;
        }
        Geometry g{};
        for (int i = 0; i < 4; ++i)
        {
            ModelVertex& v = g.vertices[i];
            for (int a = 0; a < 3; ++a)
                v.position[a] = at[i][a] - (c.skinned ? kBoneShift[a] : 0.f) - (c.moved ? kWorldShift[a] : 0.f);
            if (!worldFog)
                v.position[2] -= c.pushZ;
            v.uv[0] = varyingUv ? static_cast<float>(i / 2) : .5f;
            v.uv[1] = varyingUv ? static_cast<float>(1 - i % 2) : .5f;
            v.joints[0] = c.skinned ? 1 : 0;
            v.weights[0] = 1.f;
            g.normals[i] = normalOf(c.normal);
        }
        geometry.push_back(g);
        const Geometry& stored = geometry.back();
        d.model.mesh = static_cast<uint32_t>(meshes.size());
        d.normals = d.model.mesh + 1;
        meshes.push_back({d.model.mesh + 1u, stored.vertices.data(), indices,
            static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel), 44, 4, 6, c.skinned ? 1u : 0u,
            c.skinned ? 1u : 0u});
        meshes.push_back({d.model.mesh + 2u, stored.normals.data(), nullptr,
            static_cast<uint32_t>(vk_frame::MeshKind::Normals), 12, 4, 0, 0, 0});
        std::copy(std::begin(kIdentity), std::end(kIdentity), d.model.world);
        if (c.moved)
            std::copy(std::begin(kWorldShift), std::end(kWorldShift), d.model.world + 12);
        // The fault puts the same quad down in world coordinates instead.
        if (!worldFog)
            d.model.world[14] += c.pushZ;
        d.model.ordinal = ordinal;
        d.model.type = 5;
        d.model.indexCount = 6;
        d.model.vertexCount = 4;
        d.model.boneCount = c.skinned ? 2 : 0;
        d.model.palette = c.skinned ? palette : nullptr;
        d.model.image = vk_frame::unused;
        d.image = c.image;
        if (c.family == 2)
            d.cube = 0;
        if (c.family == 2 || c.family == 3)
        {
            d.hemi = kHemiWeight;
            d.sun = kSunWeight;
        }
        draws.push_back(d);
    }
};

// Planted faults, applied through inputs or a constructor argument.
enum class Fault
{
    None,
    CullNone,       // Raster cull none: the back-wound quads appear
    SortedReversed, // Blended::sorted walked backwards
    NoFog,          // fog plane 0,0,0,1
    WorldFog        // glass fog from the world position (same quad, identity world)
};

struct Pixel
{
    std::array<float, 4> scene{kSceneClear[0], kSceneClear[1], kSceneClear[2], kSceneClear[3]};
    std::array<int, 4> mask{kMaskClear[0], kMaskClear[1], kMaskClear[2], kMaskClear[3]};
    bool sceneDrawn = false, maskDrawn = false;
};

namespace detail
{
using Vec = std::array<double, 3>;
inline double dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Vec normalize(const Vec& v)
{
    const double l = std::sqrt(dot(v, v));
    return {v[0] / l, v[1] / l, v[2] / l};
}
inline double saturate(double v) { return std::clamp(v, 0.0, 1.0); }
inline std::array<double, 4> texel(const Texel& t) { return {t[0] / 255.0, t[1] / 255.0, t[2] / 255.0, t[3] / 255.0}; }
inline uint32_t face(const Vec& r)
{
    const Vec a{std::abs(r[0]), std::abs(r[1]), std::abs(r[2])};
    const int axis = a[0] >= a[1] && a[0] >= a[2] ? 0 : a[1] >= a[2] ? 1 : 2;
    return static_cast<uint32_t>(axis * 2 + (r[axis] < 0));
}

// Vertex outputs that the pixel stage reads, interpolated affinely (every
// vertex has the same clip w).
struct Varying
{
    double fade = 0, fog = 0;
    Vec light{}, hemi{}, sun{}, reflection{};
};

inline Varying vertex(const Tile& c, const std::array<float, 3>& at, bool noFog, bool worldFog = false)
{
    Varying out;
    const Vec position{at[0], at[1], at[2]};
    const auto n = normalOf(c.normal);
    Vec normal{n[0], n[1], n[2]};
    if (c.family == 5) // the normal goes through the RGBA8 encoding
        for (double& v : normal)
            v = 2 * (std::lround((v + 1) * 127.5) / 255.0) - 1;
    normal = normalize(normal);
    const Vec sun{-kSunDirection[0], -kSunDirection[1], -kSunDirection[2]};
    double fog = noFog ? 1.0 : saturate(position[0] * kFogPlane[0] + position[1] * kFogPlane[1] +
                                        position[2] * kFogPlane[2] + kFogPlane[3]);
    if (c.family == 6 && !worldFog && !noFog) // glass: model space
        fog = saturate(position[0] * kFogPlane[0] + position[1] * kFogPlane[1] +
            (position[2] - c.pushZ) * kFogPlane[2] + kFogPlane[3]);
    out.fog = fog;
    out.fade = std::abs(dot(normalize(position), normal));
    const Vec view = normalize(position); // eye at the origin
    const double d = dot(view, normal);
    out.reflection = {view[0] - 2 * d * normal[0], view[1] - 2 * d * normal[1], view[2] - 2 * d * normal[2]};
    const Vec lit = c.family == 2 ? Vec{0, 1, 0} : normal;
    for (int i = 0; i < 3; ++i)
    {
        out.light[i] = kHemiWeight * std::max(0.0, lit[1]) * kHemi[i] + kAmbient[i] +
            kSunWeight * kSunColour[i] * saturate(dot(lit, sun));
        out.hemi[i] = kHemi[i] * (0.5 + 0.5 * normal[1]);
        out.sun[i] = kSunColour[i] * dot(normal, sun);
    }
    return out;
}

inline Varying interpolate(const std::array<Varying, 4>& v, double s, double t)
{
    // Triangles (BL, TL, BR) and (TR, BR, TL).
    const bool lower = s + t <= 1;
    const Varying &o = v[lower ? 0 : 3], &a = v[lower ? 2 : 1], &b = v[lower ? 1 : 2];
    const double u = lower ? s : 1 - s, w = lower ? t : 1 - t;
    const auto mix = [&](double p, double q, double r) { return p + u * (q - p) + w * (r - p); };
    Varying out;
    out.fade = mix(o.fade, a.fade, b.fade);
    out.fog = mix(o.fog, a.fog, b.fog);
    for (int i = 0; i < 3; ++i)
    {
        out.light[i] = mix(o.light[i], a.light[i], b.light[i]);
        out.hemi[i] = mix(o.hemi[i], a.hemi[i], b.hemi[i]);
        out.sun[i] = mix(o.sun[i], a.sun[i], b.sun[i]);
        out.reflection[i] = mix(o.reflection[i], a.reflection[i], b.reflection[i]);
    }
    return out;
}

inline void shade(const Tile& c, const Varying& v, Pixel& out, std::array<double, 4>& mask)
{
    std::array<double, 4> base = texel(c.family == 5 ? kLevelImages[LevelBase] : kImages[c.image]);
    std::array<double, 4> source{base[0], base[1], base[2], base[3]};
    if (c.family == 1 || c.family == 4)
        source[3] = base[3] * v.fade;
    else if (c.family == 6)
    {
        source[3] = base[3] * (v.fade * 0.9) * 0.99 * v.fog * v.fog; // dot(x.xxx, 0.33) = 0.99 x
        for (int i = 0; i < 4; ++i)
            mask[i] = source[i] * source[3] + mask[i] * (1 - source[3]);
        out.maskDrawn = true;
        return;
    }
    else
    {
        const std::array<double, 4> env = texel(kCubeFaces[face(v.reflection)]);
        Vec light = v.light;
        if (c.family == 5)
        {
            const auto lm = texel(kLevelImages[LevelLight]), h = texel(kLevelImages[LevelHemi]);
            for (int i = 0; i < 3; ++i)
                light[i] = kAmbient[i] + lm[i] + v.sun[i] * lm[3] + v.hemi[i] * (h[0] + h[1] + h[2]) / 3.0;
        }
        for (int i = 0; i < 3; ++i)
        {
            const double albedo = c.family == 3 ? base[i] : env[i] + (base[i] - env[i]) * base[3];
            source[i] = kFogColour[i] + (light[i] * albedo * 2 - kFogColour[i]) * v.fog;
        }
        source[3] = base[3] * v.fog * v.fog;
    }
    const bool additive = c.family == 1 || c.family == 4;
    for (int i = 0; i < 3; ++i)
        out.scene[i] = static_cast<float>(source[i] * source[3] + out.scene[i] * (additive ? 1.0 : 1 - source[3]));
    out.scene[3] = static_cast<float>(source[3] * source[3] + out.scene[3] * (additive ? 1.0 : 1 - source[3]));
    out.sceneDrawn = true;
}
}

// kSize * kSize pixels, row 0 at the top (D3D NDC +y).
inline std::vector<Pixel> expected(Fault fault = Fault::None)
{
    std::vector<Pixel> image(size_t(kSize) * kSize);
    for (uint32_t y = 0; y < kSize; ++y)
        for (uint32_t x = 0; x < kSize; ++x)
        {
            const uint32_t tile = y / kTile * 4 + x / kTile;
            const double s = (x % kTile + 0.5) / kTile, t = 1 - (y % kTile + 0.5) / kTile;
            Pixel& out = image[size_t(y) * kSize + x];
            std::array<double, 4> mask{};
            for (int i = 0; i < 4; ++i)
                mask[i] = kMaskClear[i] / 255.0;
            std::vector<Tile> order;
            if (kTileCases[tile].family)
                order.push_back(kTileCases[tile]);
            if (tile == kStackTile)
                order.push_back(kStackSecond);
            if (fault == Fault::SortedReversed)
                std::reverse(order.begin(), order.end());
            for (const Tile& c : order)
            {
                if ((c.reversed && fault != Fault::CullNone) || c.wallZ < kDepth)
                    continue;
                // Attributes are per corner; a reversed quad has the same
                // surface, so the unreversed corners describe it.
                const auto at = corners(tile, false);
                std::array<detail::Varying, 4> v;
                for (int i = 0; i < 4; ++i)
                    v[i] = detail::vertex(c, at[i], fault == Fault::NoFog, fault == Fault::WorldFog);
                detail::shade(c, detail::interpolate(v, s, t), out, mask);
            }
            if (out.maskDrawn)
                for (int i = 0; i < 4; ++i)
                    out.mask[i] = static_cast<int>(std::lround(mask[i] * 255));
        }
    return image;
}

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

// Bit t set: tile t differs between two CPU images by more than the tolerance.
inline uint32_t differingTiles(const std::vector<Pixel>& want, const std::vector<Pixel>& other)
{
    uint32_t tiles = 0;
    for (size_t i = 0; i < want.size(); ++i)
    {
        uint8_t mask[4];
        for (int c = 0; c < 4; ++c)
            mask[c] = static_cast<uint8_t>(other[i].mask[c]);
        if (!sceneMatches(want[i], other[i].scene.data()) || !maskMatches(want[i], mask))
            tiles |= 1u << (i / kSize / kTile * 4 + i % kSize / kTile);
    }
    return tiles;
}
}
