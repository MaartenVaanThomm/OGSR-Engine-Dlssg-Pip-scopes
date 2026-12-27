#pragma once
// Fixture of the equipment pass and its CPU expectation. Camera at the origin
// looking +z, as R4's HUD view (mView_hud, device.cpp:184). Five quads:
//   0 Hud, z 0.5
//   1 Classic (parallax, two bones), z 0.6, partly behind 0
//   2 Flat, z 0.55
//   3 Flat, coplanar with 2 over part of it: LESS_OR_EQUAL lets it win
//   4 Hud, wound backwards: culled
// The targets start with world depth 0.5 everywhere (equipment wins over it)
// and depth 0 in one rectangle, as under an earlier nearer HUD pixel.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "raster_fixture.h"

#include "../../../../../ogsr_engine/Include/level_model_surface.h"
#include "../../../../../ogsr_engine/Include/vk_frame.h"

#include <cstring>

namespace equipment_fixture
{
using raster_fixture::kHeight;
using raster_fixture::kPixels;
using raster_fixture::kWidth;
using Vertex = level_skin::Vertex;
using Extra = level_model_surface::Vertex;

constexpr uint32_t kDraws = 5, kImages = 7, kGeneration = 3;
constexpr float kHudX = 1.25f, kHudY = 1.25f * 4.f / 3.f, kHudNear = 0.005f;
constexpr float kWorldDepth = 0.5f, kMaxDepth = 0.02f;
constexpr uint32_t kIdBase = 0xf0000000u, kClearId = 0x11111111u;
constexpr raster_fixture::Rect kNearRect{16, 80, 40, 40};
constexpr float kShift = 0.02f; // what the bone palettes add to x
// An Aref pixel whose filtered alpha is this close to the threshold is not scored.
constexpr float kAlphaMargin = 0.05f;

enum class Control { None, CullNone, DepthLess, FullRange, HandsIds, WorldProjection, Count };
inline const char* name(Control c)
{
    constexpr const char* names[]{"none", "cull_none", "depth_less", "full_range", "hands_ids", "world_projection"};
    return names[static_cast<uint32_t>(c)];
}

struct Quad
{
    float left, top, right, bottom, z; // NDC of the HUD projection
    level_model_surface::Mode mode;
    bool reversed;
    uint32_t image[3];
    float material, hemi;
};
using level_model_surface::Mode;
// The second quad set (pass "equipment_hud"): two-bone HUD materials.
enum class Set { Base, Hud };
struct Bones { uint32_t influences; float w0, w1; };
constexpr Quad kHudQuads[kDraws]{
    {-0.95f, 0.6f, -0.6f, -0.6f, 0.5f, Mode::Hud, false, {0, 1, 0}, 0.5f, 0.6f},
    {-0.55f, 0.6f, -0.2f, -0.6f, 0.5f, Mode::HudFlat, false, {4, 0, 0}, 0.2f, 0.45f},
    {-0.15f, 0.6f, 0.2f, -0.6f, 0.5f, Mode::HudFlat, false, {5, 0, 0}, 0.7f, 0.8f},
    {0.25f, 0.6f, 0.6f, -0.6f, 0.5f, Mode::Aref, false, {6, 0, 0}, 0.5f, 0.6f},
    {0.65f, 0.6f, 0.95f, -0.6f, 0.5f, Mode::HudFlat, false, {0, 0, 0}, 0.9f, 0.3f},
};
constexpr Bones kHudBones[kDraws]{{2, 0.25f, 0.75f}, {2, 0.25f, 0.75f}, {2, 0.f, 1.f}, {2, 1.f, 0.f}, {1, 1.f, 0.f}};
constexpr float kBoneStep = 4.f * kShift; // x of bone 1 in the two-bone quads; bone 0 stays

// Images: 0 gradient, 1 bump A, 2 bump B, 3 height, 4 red, 5 green, 6 blue.
constexpr Quad kQuads[kDraws]{
    {-0.9f, 0.8f, 0.0f, -0.1f, 0.5f, Mode::Hud, false, {0, 1, 0}, 0.5f, 0.6f},
    {-0.25f, 0.7f, 0.8f, -0.2f, 0.6f, Mode::Classic, false, {0, 2, 3}, 0.9f, 0.3f},
    {-0.8f, -0.25f, 0.2f, -0.85f, 0.55f, Mode::Flat, false, {4, 0, 0}, 0.2f, 0.45f},
    {-0.3f, -0.25f, 0.2f, -0.85f, 0.55f, Mode::Flat, false, {5, 0, 0}, 0.7f, 0.8f},
    {0.35f, -0.35f, 0.85f, -0.85f, 0.4f, Mode::Hud, true, {6, 1, 0}, 0.5f, 0.6f},
};

struct Scene
{
    float handsProjection[16]{}, worldProjection[16]{}, view[16]{};
    Vertex vertices[kDraws][4]{};
    Extra extra[kDraws][4]{};
    uint16_t indices[kDraws][6]{};
    float palette[kDraws][2][12]{};
    vk_game::SkinDraw draws[kDraws]{};
    vk_game::DeferredModelBinding bindings[kDraws]{};
    std::vector<uint8_t> texels[kImages];
    char names[kImages][16]{};
    vk_game::DeferredModelImage images[kImages]{};
    vk_frame::Equipment equipment{};
    const Quad* quads = kQuads;
    float shift[kDraws]{}; // what the palettes and weights add to x
};

inline void image(Scene& s, uint32_t id, uint32_t edge)
{
    vk_game::DeferredModelImage& out = s.images[id];
    std::snprintf(s.names[id], sizeof(s.names[id]), "fixture%u", id);
    out = {s.names[id], static_cast<uint32_t>(std::strlen(s.names[id])), edge, edge, 1,
        static_cast<uint32_t>(level_texture::Format::RGBA8),
        level_model_surface::hashBytes(s.texels[id].data(), s.texels[id].size()), s.texels[id].data(),
        static_cast<uint32_t>(s.texels[id].size())};
}
inline void solid(Scene& s, uint32_t id, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    for (int i = 0; i < 4; ++i)
        s.texels[id].insert(s.texels[id].end(), {r, g, b, a});
    image(s, id, 2);
}
inline raster_fixture::Texture texture(const Scene& s, uint32_t id)
{
    return {s.images[id].width, s.texels[id]};
}

inline void build(Scene& s, Set set = Set::Base)
{
    const bool hud = set == Set::Hud;
    s.quads = hud ? kHudQuads : kQuads;
    s.handsProjection[0] = kHudX;
    s.handsProjection[5] = kHudY;
    s.handsProjection[10] = s.handsProjection[11] = 1.f;
    s.handsProjection[14] = -kHudNear;
    raster_fixture::projection(s.worldProjection);
    s.view[0] = s.view[5] = s.view[10] = s.view[15] = 1.f;
    // The HUD must ignore the view's translation.
    s.view[12] = 7.f, s.view[13] = -3.f, s.view[14] = 5.f;

    constexpr uint32_t edge = 16;
    for (uint32_t y = 0; y < edge; ++y)
        for (uint32_t x = 0; x < edge; ++x)
            s.texels[0].insert(s.texels[0].end(),
                {static_cast<uint8_t>(x * 16), static_cast<uint8_t>(y * 16), 64, 255});
    image(s, 0, edge);
    solid(s, 1, 100, 200, 150, 100); // gloss r; tangent normal xyz = a, b, g
    solid(s, 2, 180, 230, 110, 160);
    solid(s, 3, 0, 0, 0, 230); // height
    solid(s, 4, 220, 40, 30, 255);
    solid(s, 5, 30, 210, 50, 255);
    solid(s, 6, 20, 50, 240, 255);

    for (uint32_t i = 0; i < kDraws; ++i)
    {
        const Quad& q = s.quads[i];
        const float corner[4][4]{{q.left, q.top, 0.1f, 0.1f}, {q.right, q.top, 0.9f, 0.1f},
            {q.right, q.bottom, 0.9f, 0.9f}, {q.left, q.bottom, 0.1f, 0.9f}};
        const bool twoBones = hud ? kHudBones[i].influences == 2 : q.mode == Mode::Classic;
        const float w0 = hud ? kHudBones[i].w0 : twoBones ? 0.5f : 1.f;
        const float w1 = hud ? (twoBones ? kHudBones[i].w1 : 0.f) : twoBones ? 0.5f : 0.f;
        const float x0 = hud ? (twoBones ? 0.f : kShift) : !twoBones ? kShift : 0.f;
        const float x1 = hud ? (twoBones ? kBoneStep : kShift) : !twoBones ? kShift : 2.f * kShift;
        s.shift[i] = w0 * x0 + w1 * x1;
        for (uint32_t k = 0; k < 4; ++k)
        {
            Vertex& v = s.vertices[i][k];
            v.position[0] = corner[k][0] * q.z / kHudX - s.shift[i];
            v.position[1] = corner[k][1] * q.z / kHudY;
            v.normal[2] = -1.f;
            v.joints[1] = twoBones ? 1 : 0;
            v.weights[0] = w0;
            v.weights[1] = w1;
            Extra& x = s.extra[i][k];
            x.uv[0] = corner[k][2], x.uv[1] = corner[k][3];
            x.tangent[0] = 1.f;
            x.binormal[1] = -1.f;
        }
        constexpr uint16_t front[6]{0, 1, 2, 0, 2, 3}, back[6]{0, 2, 1, 0, 3, 2};
        std::memcpy(s.indices[i], q.reversed ? back : front, sizeof(front));
        for (uint32_t b = 0; b < 2; ++b)
        {
            float* rows = s.palette[i][b];
            rows[0] = rows[5] = rows[10] = 1.f;
            rows[3] = b ? x1 : x0;
        }

        vk_game::SkinDraw& d = s.draws[i];
        d.words[0] = i;
        d.words[1] = 1;
        d.words[2] = 7;
        d.words[9] = 6;
        d.words[10] = 4;
        d.words[11] = twoBones ? 2 : 1;
        d.words[12] = twoBones ? 2 : 1;
        d.words[14] = kGeneration;
        float world[16]{};
        world[0] = world[5] = world[10] = world[15] = 1.f;
        world[14] = q.z;
        std::memcpy(&d.words[15], world, sizeof(world));
        std::memcpy(&d.words[31], world, sizeof(world));
        d.palette = d.previousPalette = s.palette[i][0];
        d.vertices = s.vertices[i];
        d.vertexCount = 4;
        d.indices = s.indices[i];
        d.indexCount = 6;

        vk_game::DeferredModelBinding& b = s.bindings[i];
        b.mode = static_cast<uint32_t>(q.mode);
        b.material = q.material;
        b.parallax = q.mode == Mode::Classic ? 0.2f : 0.f;
        b.alphaRef = q.mode == Mode::Aref ? 0.5f : 0.f;
        for (int k = 0; k < 3; ++k)
        {
            b.positive[k] = 0.9f;
            b.negative[k] = q.hemi; // the normal is -z, so z is used
        }
        b.geometryVertices = s.extra[i];
        b.geometryVertexCount = 4;
        b.geometryHash = level_model_surface::detail::hashVerticesLe(s.extra[i], 4);
        const uint32_t stages = level_model_surface::stageCount(q.mode);
        for (uint32_t k = 0; k < 6; ++k)
            b.images[k] = k < stages ? q.image[k] : vk_game::deferredImageUnused;
    }
    s.equipment = {s.draws, s.bindings, kDraws, 0};
}

struct Tolerance
{
    double edgePx = 0, albedoCodes = 0, normal = 0, depth = 0, ndc = 0, maxUnscored = 0, minControlPixels = 0;
};
inline bool load(const std::string& path, Tolerance& out)
{
    return raster_fixture::load(path, {{"edge_px", &out.edgePx}, {"albedo_codes", &out.albedoCodes},
        {"normal_absolute", &out.normal}, {"depth_absolute", &out.depth}, {"ndc_absolute", &out.ndc},
        {"max_unscored_fraction", &out.maxUnscored}, {"min_control_pixels", &out.minControlPixels}});
}

struct Pixel
{
    uint32_t id = kClearId;
    float albedo[4]{}; // 0..255
    float position[4]{};
    float ndc = kWorldDepth;
};
struct Image
{
    std::vector<Pixel> pixels;
    std::vector<uint8_t> scored;
    size_t covered = 0, unscored = 0;
};

// The position plane's octahedral normal and surface word
// (level_gbuffer_shader.h).
inline void octahedral(const float n[3], float out[2])
{
    const float inv = 1.f / (std::fabs(n[0]) + std::fabs(n[1]) + std::fabs(n[2]));
    float x = n[0] * inv, y = n[1] * inv;
    if (n[2] * inv < 0.f)
    {
        const float ox = x, oy = y;
        x = (1.f - std::fabs(oy)) * (ox >= 0.f ? 1.f : -1.f);
        y = (1.f - std::fabs(ox)) * (oy >= 0.f ? 1.f : -1.f);
    }
    out[0] = x * 0.5f + 0.5f, out[1] = y * 0.5f + 0.5f;
}
inline float packSurface(float hemi, float material)
{
    const uint32_t h = static_cast<uint32_t>(std::clamp(hemi, 0.f, 1.f) * 255.9f);
    const uint32_t m = static_cast<uint32_t>(static_cast<int>((material / 1.333333333f) * 31.0f)) & 31u;
    uint32_t packed = 0x40000000u | ((h & 255u) << 13) | (m << 21);
    if (!(packed & 0x02000000u))
        packed |= 0x04000000u;
    if (m & 16u)
        packed |= 0x80000000u;
    float out;
    std::memcpy(&out, &packed, 4);
    return out;
}
inline void normalize(float v[3])
{
    const float inv = 1.f / std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    v[0] *= inv, v[1] *= inv, v[2] *= inv;
}

// What level_model_shader.h writes for one covered pixel of a quad facing the
// camera: tangent (1,0,0), binormal (0,-1,0), normal (0,0,-1).
inline Pixel shade(const Scene& s, const Quad& q, size_t at, float u, float v)
{
    Pixel out;
    const float px = static_cast<float>(at % kWidth) + 0.5f, py = static_cast<float>(at / kWidth) + 0.5f;
    float normal[3]{0.f, 0.f, -1.f}, depth = q.z, gloss = 2.f / 255.f;
    float height = 0.f;
    if (q.mode == Mode::Classic)
    {
        height = raster_fixture::sample(texture(s, q.image[2]), u, v, true)[3];
        // Camera at the origin: the view position has no translation.
        const float view[3]{(px / kWidth * 2.f - 1.f) * q.z / kHudX, (1.f - py / kHeight * 2.f) * q.z / kHudY, q.z};
        float eye[3]{-view[0], view[1], view[2]}; // dot(-view, T, B, N)
        normalize(eye);
        u += (height - 0.5f) * 0.2f * eye[0];
        v += (height - 0.5f) * 0.2f * eye[1];
    }
    const std::array<float, 4> albedo = raster_fixture::sample(texture(s, q.image[0]), u, v, true);
    if (q.mode == Mode::Flat || q.mode == Mode::Aref || q.mode == Mode::HudFlat)
    {
        depth += -1.f * 0.025f;
        if (q.mode == Mode::HudFlat)
            gloss = 0.f; // deffer_base_hud_flat in dry weather
    }
    else
    {
        const std::array<float, 4> bump = raster_fixture::sample(texture(s, q.image[1]), u, v, true);
        gloss = bump[0];
        float t[3]{2.f * bump[3] - 1.f, 2.f * bump[2] - 1.f, 2.f * bump[1] - 1.f};
        if (q.mode == Mode::Hud)
            t[2] += 1.f;
        normal[0] = t[0], normal[1] = -t[1], normal[2] = -t[2];
        normalize(normal);
        depth += normal[2] * height * 0.05f;
    }
    for (int c = 0; c < 3; ++c)
        out.albedo[c] = albedo[c] * 255.f;
    out.albedo[3] = gloss * 255.f;
    octahedral(normal, out.position);
    out.position[2] = depth;
    out.position[3] = packSurface(q.hemi, q.material);
    return out;
}

inline Image expected(const Scene& s, const Tolerance& t, Control control = Control::None)
{
    Image out{std::vector<Pixel>(kPixels), std::vector<uint8_t>(kPixels, 1)};
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
            if (kNearRect.contains(x, y))
                out.pixels[y * kWidth + x].ndc = 0.f;
    std::vector<uint8_t> covered(kPixels);
    const bool world = control == Control::WorldProjection;
    const float* projection = world ? s.worldProjection : s.handsProjection;
    for (uint32_t i = 0; i < kDraws; ++i)
    {
        const Quad& q = s.quads[i];
        for (uint32_t first = 0; first < 6; first += 3)
        {
            raster_fixture::Point p[3];
            for (int k = 0; k < 3; ++k)
            {
                const uint16_t index = s.indices[i][first + k];
                const float x = s.vertices[i][index].position[0] + s.shift[i];
                const float y = s.vertices[i][index].position[1];
                // triangle() projects with the raster_fixture projection.
                p[k] = {x * projection[0] / raster_fixture::kProjectionX,
                    y * projection[5] / raster_fixture::kProjectionY, q.z, s.extra[i][index].uv[0],
                    s.extra[i][index].uv[1]};
            }
            raster_fixture::triangle(p, control != Control::CullNone, t.edgePx, out.scored,
                [&](size_t at, float ndcWorld, float u, float v) {
                    // Both projections map z to 1 - near / z.
                    const float nearPlane = world ? raster_fixture::kNear : kHudNear;
                    const float ndc = (1.f - (1.f - ndcWorld) * nearPlane / raster_fixture::kNear) *
                        (control == Control::FullRange ? 1.f : kMaxDepth);
                    covered[at] = 1;
                    Pixel& pixel = out.pixels[at];
                    if (q.mode == Mode::Aref)
                    {
                        // The cutout: a rejected texel writes no ID, depth or colour.
                        const float alpha = raster_fixture::sample(texture(s, q.image[0]), u, v, true)[3];
                        const float ref = s.bindings[i].alphaRef;
                        if (std::fabs(alpha - ref) < kAlphaMargin)
                            out.scored[at] = 0;
                        if (alpha < ref)
                            return;
                    }
                    if (control == Control::DepthLess ? !(ndc < pixel.ndc) : !(ndc <= pixel.ndc))
                        return;
                    pixel = shade(s, q, at, u, v);
                    pixel.id = (control == Control::HandsIds ? 0xe0000000u : kIdBase) | i;
                    pixel.ndc = ndc;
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

// Pixels scored in want that got differs from.
inline uint32_t differing(const Image& want, const std::vector<Pixel>& got, const Tolerance& t)
{
    uint32_t wrong = 0;
    for (size_t at = 0; at < kPixels; ++at)
    {
        if (!want.scored[at])
            continue;
        const Pixel& a = want.pixels[at];
        const Pixel& b = got[at];
        bool differs = a.id != b.id || std::fabs(a.ndc - b.ndc) > t.ndc;
        for (int c = 0; c < 4; ++c)
            differs |= std::fabs(a.albedo[c] - b.albedo[c]) > t.albedoCodes;
        for (int c = 0; c < 2; ++c)
            differs |= std::fabs(a.position[c] - b.position[c]) > t.normal;
        differs |= std::fabs(a.position[2] - b.position[2]) > t.depth;
        differs |= std::memcmp(&a.position[3], &b.position[3], 4) != 0;
        wrong += differs;
    }
    return wrong;
}
}
