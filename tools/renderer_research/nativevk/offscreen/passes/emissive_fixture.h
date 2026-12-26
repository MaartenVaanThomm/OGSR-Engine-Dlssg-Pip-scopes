#pragma once
// Synthetic emissive and lamp draws over a prefilled accumulator and depth, and
// their CPU expectation. Restates R4: accum_lamp.ps (2*D, alpha 2),
// accum_emissivel.ps (D, alpha 1 - 2*m_affects.x), SRGBToLinear = pow(c, 2.2)
// (srgb.h:40), the l_special passes (models_selflight.s: depth test without
// write, no blend), CULL_CCW (r4_R_render.cpp, DEFER_SELF_ILLUM) and one-bone
// skinning with three rows a bone. Standard library and vk_frame.h only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "raster_fixture.h"

#include "../../../../../ogsr_engine/Include/vk_frame.h"

namespace emissive_fixture
{
using namespace raster_fixture;

constexpr uint32_t kImages = 1, kTextureEdge = 8, kDraws = 4, kBones = 2;
constexpr float kAccum[4]{0.125f, 0.25f, 0.375f, 0.5f}; // prefill, exact in half
constexpr float kReceiverZ = 5.f, kOccluderZ = 3.f;
// The prefilled depth lies this far behind the draws' plane, so the test passes
// without depending on equal interpolation.
constexpr float kDepthMargin = 0.0001f;
constexpr float kAffects = 0.2f;
constexpr Rect kOccluder{150, 40, 40, 100};

enum class Control : uint32_t
{
    None,
    CullNone,     // the wrong-wound draw appears
    NoOccluder,   // the near depth rectangle is missing
    BoneIgnored,  // identity palette
    AffectsZero,  // m_affects.x not used
    SwapModes,    // lamp and emissive exchanged
    Count
};
inline const char* name(Control c)
{
    static constexpr const char* names[] = {
        "none", "cull_none", "no_occluder", "bone_ignored", "affects_zero", "swap_modes"};
    static_assert(std::size(names) == static_cast<size_t>(Control::Count));
    return names[static_cast<uint32_t>(c)];
}

inline Texture texture()
{
    Texture t{kTextureEdge, std::vector<uint8_t>(kTextureEdge * kTextureEdge * 4)};
    for (uint32_t y = 0; y < kTextureEdge; ++y)
        for (uint32_t x = 0; x < kTextureEdge; ++x)
        {
            uint8_t* p = &t.texels[(y * kTextureEdge + x) * 4];
            p[0] = static_cast<uint8_t>(60 + 25 * x);
            p[1] = static_cast<uint8_t>(60 + 25 * y);
            p[2] = 180;
            p[3] = 255;
        }
    return t;
}

struct Vertex // level_shadow_model::Vertex
{
    float position[3], uv[2];
    uint16_t joints[4];
    float weights[4];
};
static_assert(sizeof(Vertex) == 44);

struct Scene // frame pointers refer into the scene: do not copy
{
    std::vector<Vertex> vertices[2]; // rigid, one bone
    std::vector<uint16_t> indices{0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2}; // then the same quad wound back
    vk_frame::Mesh meshes[2]{};
    float palette[kBones * 12]{};
    vk_frame::EmissiveDraw draws[kDraws]{};
    vk_frame::Emissive emissive{};
    float viewProjection[16]{};
    Scene() = default;
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

inline void build(Scene& s, Control control = Control::None)
{
    projection(s.viewProjection);
    for (uint32_t m = 0; m < 2; ++m)
    {
        s.vertices[m].clear();
        const float corner[4][4]{{-0.5f, -0.5f, 0, 1}, {-0.5f, 0.5f, 0, 0}, {0.5f, 0.5f, 1, 0}, {0.5f, -0.5f, 1, 1}};
        for (const float(&c)[4] : corner)
            s.vertices[m].push_back({{c[0], c[1], 0.f}, {c[2], c[3]}, {uint16_t(m), 0, 0, 0}, {1.f, 0, 0, 0}});
        s.meshes[m] = {m + 1u, s.vertices[m].data(), s.indices.data(),
            static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel), sizeof(Vertex), 4,
            static_cast<uint32_t>(s.indices.size()), m, m};
    }
    // Bone 0: identity. Bone 1: x scaled by 1.5, shifted by (0.4, 0.3, 0).
    const float bones[kBones * 12]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1.5f, 0, 0, 0.4f, 0, 1, 0, 0.3f, 0, 0, 1, 0};
    std::copy(std::begin(bones), std::end(bones), s.palette);
    if (control == Control::BoneIgnored)
        std::copy(bones, bones + 12, s.palette + 12);

    const auto draw = [&](uint32_t i, level_emissive::Mode mode, uint32_t mesh, float scaleX, float scaleY, float x,
                          float y, uint32_t firstIndex) {
        vk_frame::EmissiveDraw& d = s.draws[i];
        d = {};
        const float world[16]{scaleX, 0, 0, 0, 0, scaleY, 0, 0, 0, 0, 1, 0, x, y, kReceiverZ, 1};
        std::copy(std::begin(world), std::end(world), d.model.world);
        std::copy(std::begin(world), std::end(world), d.model.objectWorld);
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                for (int k = 0; k < 4; ++k)
                    d.model.wvp[r * 4 + c] += world[r * 4 + k] * s.viewProjection[k * 4 + c];
        d.model.ordinal = i;
        d.model.mesh = mesh;
        d.model.firstIndex = firstIndex;
        d.model.indexCount = 6;
        d.model.vertexCount = 4;
        d.model.image = vk_frame::unused;
        if (mesh == 1u)
        {
            d.model.boneCount = kBones;
            d.model.palette = s.palette;
        }
        if (control == Control::SwapModes)
            mode = mode == level_emissive::Mode::Lamp ? level_emissive::Mode::Emissive : level_emissive::Mode::Lamp;
        d.mode = static_cast<uint32_t>(mode);
        d.image = 0;
    };
    draw(0, level_emissive::Mode::Lamp, 0, 2.f, 1.8f, -2.8f, 1.2f, 0);
    draw(1, level_emissive::Mode::Emissive, 1, 1.6f, 2.f, -1.2f, -1.6f, 0);
    draw(2, level_emissive::Mode::Lamp, 0, 1.6f, 1.6f, 3.6f, -2.2f, 6); // wrong winding: not drawn
    draw(3, level_emissive::Mode::Emissive, 0, 2.6f, 2.6f, 2.f, 0.8f, 0); // partly behind the occluder
    s.emissive = {s.draws, kDraws, control == Control::AffectsZero ? 0.f : kAffects};
}

struct Tolerance
{
    double edgePx = 0, absolute = 0, relative = 0, maxUnscored = 0, minControlPixels = 0;
};
inline bool load(const std::string& path, Tolerance& out)
{
    return raster_fixture::load(path, {{"edge_px", &out.edgePx}, {"accum_absolute", &out.absolute},
        {"accum_relative", &out.relative}, {"max_unscored_fraction", &out.maxUnscored},
        {"min_control_pixels", &out.minControlPixels}});
}

struct Image
{
    std::vector<float> accum; // RGBA
    std::vector<uint8_t> scored;
    size_t covered = 0, unscored = 0;
};

inline Image expected(const Scene& s, const Tolerance& t, Control control = Control::None)
{
    Image out{std::vector<float>(kPixels * 4), std::vector<uint8_t>(kPixels, 1)};
    for (size_t at = 0; at < kPixels; ++at)
        std::copy(std::begin(kAccum), std::end(kAccum), &out.accum[at * 4]);
    std::vector<uint8_t> covered(kPixels);
    const Texture albedo = texture();
    for (uint32_t i = 0; i < s.emissive.count; ++i)
    {
        const vk_frame::EmissiveDraw& d = s.emissive.draws[i];
        const vk_frame::Mesh& mesh = s.meshes[d.model.mesh];
        const Vertex* vertices = static_cast<const Vertex*>(mesh.vertices);
        for (uint32_t first = 0; first < d.model.indexCount; first += 3)
        {
            Point p[3];
            for (int k = 0; k < 3; ++k)
            {
                const Vertex& v = vertices[mesh.indices[d.model.firstIndex + first + k]];
                float local[3]{v.position[0], v.position[1], v.position[2]};
                if (mesh.influences == 2u)
                {
                    for (int r = 0; r < 3; ++r)
                    {
                        local[r] = 0.f;
                        for (int b = 0; b < 2; ++b)
                        {
                            const float* rows = d.model.palette + size_t{v.joints[b]} * 12;
                            local[r] += v.weights[b] * (v.position[0] * rows[r * 4] + v.position[1] * rows[r * 4 + 1] +
                                v.position[2] * rows[r * 4 + 2] + rows[r * 4 + 3]);
                        }
                    }
                }
                else if (mesh.influences)
                {
                    const float* rows = d.model.palette + size_t{v.joints[0]} * 12;
                    for (int r = 0; r < 3; ++r)
                        local[r] = v.position[0] * rows[r * 4] + v.position[1] * rows[r * 4 + 1] +
                            v.position[2] * rows[r * 4 + 2] + rows[r * 4 + 3];
                }
                const float* w = d.model.world;
                float world[3];
                for (int c = 0; c < 3; ++c)
                    world[c] = local[0] * w[c] + local[1] * w[4 + c] + local[2] * w[8 + c] + w[12 + c];
                p[k] = {world[0], world[1], world[2], v.uv[0], v.uv[1]};
            }
            triangle(p, control != Control::CullNone, t.edgePx, out.scored,
                [&](size_t at, float ndc, float u, float v) {
                    const uint32_t px = static_cast<uint32_t>(at % kWidth), py = static_cast<uint32_t>(at / kWidth);
                    // HUD draws use a near depth range and pass the occluder.
                    const bool hudDraw = i >= s.emissive.count - s.emissive.hudCount;
                    const bool occluded = !hudDraw && control != Control::NoOccluder && kOccluder.contains(px, py);
                    if (ndc > (occluded ? ndcDepth(kOccluderZ) : ndcDepth(kReceiverZ) + kDepthMargin))
                        return;
                    covered[at] = 1;
                    // Modes 3 and 4: models_light_red/_low, RGB only.
                    if (d.mode == 3u || d.mode == 4u)
                    {
                        for (int k = 0; k < 3; ++k)
                            out.accum[at * 4 + k] = d.mode == 4u || k == 0 ? 2.f : 0.f;
                        return;
                    }
                    const std::array<float, 4> c = sample(albedo, u, v, true);
                    const bool lamp = d.mode == static_cast<uint32_t>(level_emissive::Mode::Lamp);
                    for (int k = 0; k < 3; ++k)
                        out.accum[at * 4 + k] = std::pow(c[k], 2.2f) * (lamp ? 2.f : 1.f);
                    out.accum[at * 4 + 3] = lamp ? 2.f : 1.f - 2.f * s.emissive.affects;
                });
        }
    }
    for (size_t at = 0; at < kPixels; ++at)
    {
        out.covered += covered[at];
        out.unscored += !out.scored[at];
    }
    return out;
}

inline uint32_t differing(const Image& want, const std::vector<float>& got, const Tolerance& t)
{
    uint32_t wrong = 0;
    for (size_t at = 0; at < kPixels; ++at)
    {
        if (!want.scored[at])
            continue;
        bool bad = false;
        for (int c = 0; c < 4; ++c)
        {
            const double value = want.accum[at * 4 + c];
            bad |= !(std::abs(got[at * 4 + c] - value) <= t.absolute + t.relative * std::abs(value));
        }
        wrong += bad;
    }
    return wrong;
}
}
