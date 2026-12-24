#pragma once
// Distant LOD quads and mipmapped grass drawn over an existing G-buffer, and the
// CPU expectation. Restates R4: lod.vs / lod.ps (two ends, uv and hemi blended
// by the factor, alpha scaled and clipped at 96/255, normal from the hemi
// image), details_lod.s (depth test and write, back faces culled, QuadIB
// 0,1,2 3,2,1), trilinear mip selection with a -0.5 bias (smp_base, smp_linear),
// lod before detail objects (r4_R_render.cpp), deffer_grass for the grass.
// Every quad faces the camera at one depth, so the mip level is exact on the
// CPU. Anisotropic filtering has no expectation (implementation defined): the
// device pass only requires 1x and 16x to differ on an oblique surface.
// Standard library and vk_frame.h only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "grass_fixture.h"
#include "raster_fixture.h"

namespace grass_distant_fixture
{
using grass_fixture::kHeight;
using grass_fixture::kPixels;
using grass_fixture::kWidth;
using grass_fixture::Planes;
using raster_fixture::Rect;

constexpr uint32_t kEdge = 64, kLevels = 7;
constexpr uint32_t kImages = 2; // base, hemi/normal
constexpr float kBias = -0.5f, kGloss = 0.4f, kAlphaRef = 0.5f;
constexpr uint32_t kBelowId = 0x00000123u; // the earlier geometry's object ID
constexpr uint8_t kBelowAlbedo[4]{10, 200, 90, 33};
constexpr float kBelowPosition[4]{0.25f, 0.75f, 12.f, 0.5f};
constexpr Rect kNear{40, 60, 30, 70}; // earlier geometry in front of everything

constexpr uint32_t kGrassFloorId = 0x40000000u; // grass batch 0

enum class Control : uint32_t
{
    None,
    LodCullNone, // the wrong-wound quad appears
    Clear,       // the earlier geometry is lost
    NoMips,      // only mip 0 is uploaded
    NoBias,      // r__tf_mipbias ignored
    FactorZero,  // the blend factor of the two ends ignored
    UvSwapped,   // the two ends' uv exchanged
    NoLods,
    Count
};
inline const char* name(Control c)
{
    static constexpr const char* names[] = {
        "none", "lod_cull_none", "clear", "no_mips", "no_bias", "factor_zero", "uv_swapped", "no_lods"};
    static_assert(std::size(names) == static_cast<size_t>(Control::Count));
    return names[static_cast<uint32_t>(c)];
}

// Level L of an image: square, a colour of its own with a ramp across x.
inline raster_fixture::Texture mip(uint32_t image, uint32_t level)
{
    raster_fixture::Texture t{kEdge >> level, {}};
    t.texels.resize(size_t{t.edge} * t.edge * 4);
    for (uint32_t y = 0; y < t.edge; ++y)
        for (uint32_t x = 0; x < t.edge; ++x)
        {
            uint8_t* p = &t.texels[(y * t.edge + x) * 4];
            const uint32_t ramp = 3 * (x * 8 / t.edge);
            if (image == 0) // base: opaque
            {
                p[0] = static_cast<uint8_t>(30 + 30 * level + ramp);
                p[1] = static_cast<uint8_t>(220 - 28 * level);
                p[2] = static_cast<uint8_t>(60 + ramp);
                p[3] = 255;
            }
            else // packed normal and hemi
            {
                p[0] = static_cast<uint8_t>(140 + 14 * level + ramp);
                p[1] = static_cast<uint8_t>(200 - 10 * level);
                p[2] = static_cast<uint8_t>(230 - 6 * level);
                p[3] = static_cast<uint8_t>(120 + 18 * level + ramp);
            }
        }
    return t;
}

struct Quad // a camera-facing rectangle at depth z, and its uv span
{
    float x, y, w, h, z, span;
};
// LOD: the drawn rectangle is a quarter of the way from one end to the other.
// Spans are chosen for magnification and for levels between 1 and 5.
constexpr Quad kLods[4]{{-3.6f, 2.f, 1.6f, 1.6f, 4.f, 0.5f}, // magnified
    {-1.4f, 2.2f, 1.8f, 1.8f, 4.f, 3.f}, {0.9f, 2.4f, 2.4f, 2.4f, 5.f, 9.f},
    {-2.8f, -0.4f, 1.6f, 1.6f, 4.f, 2.f}};
constexpr uint32_t kReversed = 3;   // wrong winding: not drawn
constexpr Quad kClipped{-0.6f, -0.4f, 1.6f, 1.6f, 4.f, 1.f}; // alpha 80/255: clipped
// Grass: in front of LOD 2, behind LOD 2, and beside them.
constexpr Quad kGrass[3]{{0.6f, -0.6f, 1.6f, 1.6f, 4.f, 6.f}, {1.6f, 0.6f, 2.4f, 2.4f, 6.f, 12.f},
    {-4.2f, -2.6f, 2.f, 2.f, 5.f, 5.f}};

struct Scene // frame pointers refer into the scene: do not copy
{
    std::vector<level_meadow::LodVertex> lods[2];
    grass_fixture::Vertex vertices[4]{};
    uint16_t indices[6]{0, 1, 2, 0, 2, 3};
    std::vector<float> instances[3];
    vk_frame::Mesh meshes[3]{};
    std::vector<grass_fixture::Vertex> quads[3];
    vk_frame::GrassBatch batches[3]{};
    vk_frame::LodGroup groups[2]{};
    vk_frame::Meadow meadow{};
    vk_frame::Wind wind{};
    float view[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float projection[16]{};
    Scene() = default;
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

inline constexpr uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a)
{
    return a << 24 | r << 16 | g << 8 | b; // D3DCOLOR
}

inline void build(Scene& s, Control control = Control::None)
{
    raster_fixture::projection(s.projection);
    const auto lod = [&](std::vector<level_meadow::LodVertex>& out, const Quad& q, uint32_t alpha, bool reversed) {
        // QuadIB order: top left, top right, bottom left, bottom right.
        const float corner[4][4]{{q.x, q.y, 0, 0}, {q.x + q.w, q.y, 1, 0}, {q.x, q.y - q.h, 0, 1},
            {q.x + q.w, q.y - q.h, 1, 1}};
        for (int i = 0; i < 4; ++i)
        {
            const float* c = corner[reversed && (i == 1 || i == 2) ? 3 - i : i];
            level_meadow::LodVertex v{};
            const float p0[3]{c[0] - 0.25f, c[1], q.z}, p1[3]{c[0] + 0.25f, c[1], q.z};
            std::memcpy(v.p0, p0, 12);
            std::memcpy(v.p1, p1, 12);
            // color_rgba(sun0, sun1, alpha, factor); 64/255 is the nominal factor
            v.sunAf = rgba(200, 90, alpha, control == Control::FactorZero ? 0 : 64);
            const float near0[2]{c[2] * q.span, c[3] * q.span}, far1[2]{c[2] * q.span * 2.f, c[3] * q.span * 2.f};
            const bool swap = control == Control::UvSwapped;
            std::memcpy(v.t0, swap ? far1 : near0, 8);
            std::memcpy(v.t1, swap ? near0 : far1, 8);
            v.rgbh0 = rgba(1, 2, 3, 40);
            v.rgbh1 = rgba(4, 5, 6, 70);
            out.push_back(v);
        }
    };
    for (auto& group : s.lods)
        group.clear();
    lod(s.lods[0], kLods[0], 200, false);
    lod(s.lods[0], kLods[1], 200, false);
    lod(s.lods[1], kLods[2], 255, false);
    lod(s.lods[1], kLods[3], 200, true);
    lod(s.lods[1], kClipped, 80, false);
    for (int i = 0; i < 2; ++i)
        s.groups[i] = {s.lods[i].data(), static_cast<uint32_t>(s.lods[i].size()), 0, 1, 0};

    for (uint32_t b = 0; b < 3; ++b)
    {
        const Quad& q = kGrass[b];
        const auto vertex = [](float x, float y, float u, float v) {
            return grass_fixture::Vertex{{x, y, 0.f}, {u, v, 0.f}};
        };
        s.quads[b] = {vertex(0, -q.h, 0, q.span), vertex(0, 0, 0, 0), vertex(q.w, 0, q.span, 0),
            vertex(q.w, -q.h, q.span, q.span)};
        s.meshes[b] = {b + 1u, s.quads[b].data(), s.indices, static_cast<uint32_t>(vk_frame::MeshKind::Grass),
            sizeof(grass_fixture::Vertex), 4, 6, 0, 0};
        s.instances[b].clear();
        grass_fixture::addInstance(s.instances[b], 1.f, q.x, q.y, q.z, 0.5f, 1.f, 1.f, 0, 1, 0); // no waving
        s.batches[b] = {s.instances[b].data(), 1, b, 0, b};
    }

    s.meadow = {};
    s.meadow.grass = s.batches;
    s.meadow.grassCount = 3;
    s.meadow.lods = s.groups;
    s.meadow.lodCount = control == Control::NoLods ? 0 : 2;
    s.meadow.alphaRef = kAlphaRef;
    s.meadow.gloss = kGloss;
    s.wind = {};
    s.wind.image = 0;
}

struct Tolerance
{
    double edgePx = 0, albedoCodes = 0, normal = 0, depth = 0, ndc = 0, hemiCodes = 0, maxUnscored = 0,
           minControlPixels = 0;
};
inline bool load(const std::string& path, Tolerance& out)
{
    return raster_fixture::load(path,
        {{"edge_px", &out.edgePx}, {"albedo_codes", &out.albedoCodes}, {"normal_absolute", &out.normal},
            {"depth_absolute", &out.depth}, {"ndc_absolute", &out.ndc}, {"hemi_codes", &out.hemiCodes},
            {"max_unscored", &out.maxUnscored}, {"min_control_pixels", &out.minControlPixels}});
}

// Trilinear: texelsPerPixel is the footprint at level 0.
inline std::array<float, 4> sample(uint32_t image, float u, float v, float texelsPerPixel)
{
    const float level = std::clamp(std::log2(texelsPerPixel) + kBias, 0.f, static_cast<float>(kLevels - 1));
    const uint32_t low = static_cast<uint32_t>(level), high = std::min(low + 1, kLevels - 1);
    const float weight = std::round((level - static_cast<float>(low)) * 256.f) / 256.f;
    const auto a = raster_fixture::sample(mip(image, low), u, v, true);
    const auto b = raster_fixture::sample(mip(image, high), u, v, true);
    std::array<float, 4> out{};
    for (int c = 0; c < 4; ++c)
        out[c] = a[c] + (b[c] - a[c]) * weight;
    return out;
}

struct Image
{
    grass_fixture::Image g; // position: x, y, depth; surface: the packed half
    size_t lod = 0, grass = 0, below = 0;
};

inline Image expected(const Tolerance& tolerance)
{
    Image out;
    grass_fixture::Image& g = out.g;
    const float belowNdc = raster_fixture::ndcDepth(kBelowPosition[2]);
    const float nearNdc = raster_fixture::ndcDepth(0.5f);
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            const size_t at = size_t{y} * kWidth + x;
            g.id[at] = kBelowId;
            std::memcpy(&g.albedo[at * 4], kBelowAlbedo, 4);
            for (int c = 0; c < 3; ++c)
                g.position[at * 3 + c] = kBelowPosition[c];
            g.surface[at] = grass_fixture::exactHalf(kBelowPosition[3]);
            g.depth[at] = kNear.contains(x, y) ? nearNdc : belowNdc;
        }
    // Pixels per world unit at depth 1.
    constexpr float kScale = raster_fixture::kProjectionX * 0.5f * kWidth;
    const auto draw = [&](const Quad& q, const auto& pixel) {
        const raster_fixture::Point top[3]{{q.x, q.y, q.z, 0, 0}, {q.x + q.w, q.y, q.z, 1, 0},
            {q.x, q.y - q.h, q.z, 0, 1}};
        const raster_fixture::Point bottom[3]{{q.x + q.w, q.y - q.h, q.z, 1, 1}, {q.x, q.y - q.h, q.z, 0, 1},
            {q.x + q.w, q.y, q.z, 1, 0}};
        for (const auto* tri : {&top, &bottom})
            raster_fixture::triangle(*tri, true, tolerance.edgePx, g.scored,
                [&](size_t at, float ndc, float u, float v) {
                    if (ndc <= g.depth[at])
                        pixel(at, ndc, u, v);
                });
    };
    const auto write = [&](size_t at, float ndc, uint32_t id, const std::array<float, 4>& albedo, float gloss,
                           const float (&n)[3], float depth, float hemi, float material) {
        const float l1 = std::abs(n[0]) + std::abs(n[1]) + std::abs(n[2]);
        float ox = n[0] / l1, oy = n[1] / l1;
        if (n[2] < 0.f)
        {
            const float x = ox, y = oy;
            ox = (1.f - std::abs(y)) * (x >= 0.f ? 1.f : -1.f);
            oy = (1.f - std::abs(x)) * (y >= 0.f ? 1.f : -1.f);
        }
        g.depth[at] = ndc;
        g.id[at] = id;
        for (int c = 0; c < 3; ++c)
            g.albedo[at * 4 + c] = static_cast<uint8_t>(std::lround(albedo[c] * 255.f));
        g.albedo[at * 4 + 3] = static_cast<uint8_t>(std::lround(gloss * 255.f));
        g.position[at * 3] = ox * 0.5f + 0.5f;
        g.position[at * 3 + 1] = oy * 0.5f + 0.5f;
        g.position[at * 3 + 2] = depth + n[2] * 0.025f;
        g.surface[at] = grass_fixture::surfaceHalf(hemi, material);
    };

    // LOD quads first, in group order.
    constexpr float kFactor = 64.f / 255.f;
    const struct
    {
        Quad q;
        uint32_t group, alpha;
    } lods[]{{kLods[0], 0, 200}, {kLods[1], 0, 200}, {kLods[2], 1, 255}, {kClipped, 1, 80}};
    for (const auto& l : lods)
    {
        // The ends are 0.25 either side; the blended quad sits at factor - 0.5.
        Quad q = l.q;
        q.x += (kFactor - 0.5f) * 0.5f;
        const float pixels = q.w * kScale / q.z;
        const float texels0 = q.span * kEdge / pixels, texels1 = texels0 * 2.f;
        draw(q, [&](size_t at, float ndc, float s, float t) {
            const auto base0 = sample(0, s * q.span, t * q.span, texels0);
            const auto base1 = sample(0, s * q.span * 2.f, t * q.span * 2.f, texels1);
            const auto hemi0 = sample(1, s * q.span, t * q.span, texels0);
            const auto hemi1 = sample(1, s * q.span * 2.f, t * q.span * 2.f, texels1);
            std::array<float, 4> d{};
            for (int c = 0; c < 4; ++c)
                d[c] = base0[c] + (base1[c] - base0[c]) * kFactor;
            d[3] *= l.alpha / 255.f;
            if (d[3] < 96.f / 255.f)
                return;
            float n[3];
            for (int c = 0; c < 3; ++c)
                n[c] = (hemi0[c] * 2.f - 1.f) + ((hemi1[c] * 2.f - 1.f) - (hemi0[c] * 2.f - 1.f)) * kFactor;
            const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            for (float& c : n)
                c /= length;
            const float scale = (40.f / 255.f + (70.f / 255.f - 40.f / 255.f) * kFactor) * 3.1f;
            const float hemi = (hemi0[3] + (hemi1[3] - hemi0[3]) * kFactor) * scale;
            write(at, ndc, 0x50000000u | l.group, d, 2.f / 255.f, n, q.z, hemi, 0.f);
            ++out.lod;
        });
    }
    for (uint32_t b = 0; b < 3; ++b)
    {
        const Quad& q = kGrass[b];
        const float texels = q.span * kEdge / (q.w * kScale / q.z);
        const float n[3]{0.f, 1.f, 0.f}; // the ground normal
        draw(q, [&](size_t at, float ndc, float s, float t) {
            const auto albedo = sample(0, s * q.span, t * q.span, texels);
            write(at, ndc, 0x40000000u | b, albedo, kGloss, n, q.z, 0.5f, 0.15f);
            ++out.grass;
        });
    }
    for (size_t at = 0; at < kPixels; ++at)
    {
        out.below += g.id[at] == kBelowId;
        g.covered += g.id[at] != kBelowId;
        g.unscored += !g.scored[at];
    }
    return out;
}

// Scored LOD pixels the deferred resolve would skip: it lights object ID != 0
// with depth > 0.
inline uint32_t unresolvedLod(const grass_fixture::Image& want, const Planes& got)
{
    uint32_t count = 0;
    for (size_t at = 0; at < kPixels; ++at)
        if (want.scored[at] && (want.id[at] & 0xf0000000u) == 0x50000000u)
            count += !got.id[at] || !(got.depth[at] > 0.f) ||
                !(grass_fixture::halfToFloat(got.position[at * 4 + 2]) > 0.f);
    return count;
}

// Grass batch 0 alone, laid flat below the eye so its footprint is anisotropic.
inline void floorScene(Scene& s)
{
    const auto vertex = [](float x, float z, float u, float v) {
        return grass_fixture::Vertex{{x, 0.f, z}, {u, v, 0.f}};
    };
    s.quads[0] = {vertex(0, 2, 0, 10), vertex(0, 10, 0, 0), vertex(6, 10, 6, 0), vertex(6, 2, 6, 10)};
    s.instances[0].clear();
    grass_fixture::addInstance(s.instances[0], 1.f, -3.f, -1.f, 0.f, 0.5f, 1.f, 1.f, 0, 1, 0);
    s.meshes[0].vertices = s.quads[0].data();
    s.batches[0].instances = s.instances[0].data();
    s.meadow.grassCount = 1;
    s.meadow.lodCount = 0;
}

// Pixels, among those the reference scores, where any plane is out of tolerance.
// The surface word keeps the hemi code in its low byte.
inline uint32_t differing(const grass_fixture::Image& want, const Planes& got, const Tolerance& t)
{
    uint32_t wrong = 0;
    for (size_t at = 0; at < kPixels; ++at)
    {
        if (!want.scored[at])
            continue;
        bool bad = got.id[at] != want.id[at];
        for (int c = 0; c < 4; ++c)
            bad |= std::abs(int{got.albedo[at * 4 + c]} - int{want.albedo[at * 4 + c]}) > t.albedoCodes;
        for (int c = 0; c < 2; ++c)
            bad |= !(std::abs(grass_fixture::halfToFloat(got.position[at * 4 + c]) - want.position[at * 3 + c]) <=
                t.normal);
        bad |= !(std::abs(grass_fixture::halfToFloat(got.position[at * 4 + 2]) - want.position[at * 3 + 2]) <= t.depth);
        const uint16_t word = got.position[at * 4 + 3], expect = want.surface[at];
        bad |= (word & 0xff00u) != (expect & 0xff00u) ||
            std::abs(int{word & 0xffu} - int{expect & 0xffu}) > t.hemiCodes;
        bad |= !(std::abs(got.depth[at] - want.depth[at]) <= t.ndc);
        wrong += bad;
    }
    return wrong;
}
}
