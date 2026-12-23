#pragma once
// Synthetic sun-shadow scene and its CPU expectation. Nothing here reads the
// GPU pass: the expected depth comes from the fixture data and a C++
// restatement of the level_shadow_*.h vertex math and D3D raster rules.
// Standard library and vk_frame.h only, so tests/ can check it without a device.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "../../../../../ogsr_engine/Include/vk_frame.h"

namespace sun_fixture
{
constexpr uint32_t kNearEdge = 1536, kFarEdge = 1024;
constexpr uint32_t kTextureEdge = 64;
constexpr uint32_t kAlphaImage = 0, kWavesImage = 1; // level texture IDs
constexpr uint32_t kBones = 4;
constexpr float kAlphaRef = 0.5f;

enum class Kind : uint32_t
{
    Opaque,
    Alternate,
    Cutout,
    Trunk,
    Still,
    Branch,
    Rigid,
    RigidAlpha,
    Skinned,
    SkinnedAlpha,
    Count
};
constexpr uint8_t kNoKind = 255;
inline const char* name(Kind k)
{
    static constexpr const char* names[] = {"opaque", "alternate", "cutout", "trunk", "still", "branch", "rigid",
        "rigid_alpha", "skinned", "skinned_alpha"};
    static_assert(std::size(names) == static_cast<size_t>(Kind::Count));
    return names[static_cast<uint32_t>(k)];
}

enum class Control : uint32_t
{
    None,
    // Removal of one caster, in Kind order.
    RemoveOpaque,
    RemoveAlternate,
    RemoveCutout,
    RemoveTrunk,
    RemoveStill,
    RemoveBranch,
    RemoveRigid,
    RemoveRigidAlpha,
    RemoveSkinned,
    RemoveSkinnedAlpha,
    ShiftMatrix,        // every cascade transform and model wvp by 32/edge in clip x
    NormalForAlternate, // the set 0 mesh with the same buffer and range
    IgnoreCutout,       // alphaRef 0
    IdentityPalette,
    NoWind,
    CulledFacesFront,  // the wrongly wound casters wound correctly
    CullOpaqueStatic,  // r_smap_2side off
    Count
};

inline const char* name(Control c)
{
    static constexpr const char* names[] = {"none", "remove_opaque", "remove_alternate", "remove_cutout",
        "remove_trunk", "remove_still", "remove_branch", "remove_rigid", "remove_rigid_alpha", "remove_skinned",
        "remove_skinned_alpha", "shift_matrix", "normal_for_alternate", "ignore_cutout", "identity_palette",
        "no_wind", "culled_faces_front", "cull_opaque_static"};
    static_assert(std::size(names) == static_cast<size_t>(Control::Count));
    return names[static_cast<uint32_t>(c)];
}

struct Vertex32 // set 0 level vertex
{
    float position[3];
    uint8_t pad[4];
    uint8_t tangent[4], binormal[4];
    int16_t uv[4]; // uvOffset 24 reads uv[0..1], uvOffset 28 reads uv[2..3]
};
static_assert(sizeof(Vertex32) == 32);
struct Vertex12
{
    float position[3];
};
struct ModelVertex // level_shadow_model::Vertex
{
    float position[3], uv[2];
    uint16_t joints[4];
    float weights[4];
};
static_assert(sizeof(ModelVertex) == 44);

struct Texture // RGBA8, one mip
{
    std::vector<uint8_t> texels;
};
inline Texture alphaTexture() // left half opaque, right half clear
{
    Texture t;
    for (uint32_t y = 0; y < kTextureEdge; ++y)
        for (uint32_t x = 0; x < kTextureEdge; ++x)
            t.texels.insert(t.texels.end(), {255, 255, 255, static_cast<uint8_t>(x < kTextureEdge / 2 ? 255 : 0)});
    return t;
}
constexpr uint8_t kWaves[4] = {230, 90, 200, 255};
inline Texture wavesTexture() // one colour, so the sample position cannot matter
{
    Texture t;
    for (uint32_t i = 0; i < kTextureEdge * kTextureEdge; ++i)
        t.texels.insert(t.texels.end(), std::begin(kWaves), std::end(kWaves));
    return t;
}

using Matrix = std::array<float, 16>; // row-major, row vectors
inline Matrix ortho(float scale, float depthScale, float depthOffset)
{
    Matrix m{};
    m[0] = m[5] = scale;
    m[10] = depthScale;
    m[14] = depthOffset;
    m[15] = 1.f;
    return m;
}
inline Matrix translated(const Matrix& transform, float x, float y, float z) // translate, then transform
{
    Matrix m = transform;
    for (int j = 0; j < 4; ++j)
        m[12 + j] += x * transform[j] + y * transform[4 + j] + z * transform[8 + j];
    return m;
}

// One scene, pointing into its own storage. Not copyable.
struct Scene
{
    std::vector<Vertex32> vertices0[2];
    std::vector<uint16_t> indices0[2];
    std::vector<Vertex12> vertices1;
    std::vector<uint16_t> indices1;
    vk_game::VertexSource vertexSources[2][2]{};
    vk_game::IndexSource indexSources[2][2]{};
    vk_frame::LevelBuffers level{};

    std::deque<std::vector<float>> instances;
    std::vector<vk_frame::LevelDraw> statics;
    std::vector<vk_frame::TreeDraw> trees;
    std::vector<vk_frame::PassItem> items;
    std::vector<vk_frame::ModelDraw> models[3];
    std::vector<ModelVertex> meshVertices[5];
    std::vector<uint16_t> meshIndices;
    std::vector<vk_frame::Mesh> meshes;
    std::deque<std::vector<float>> palettes;
    vk_frame::Wind wind{};
    vk_frame::SunShadows sun{};
    bool twoSidedStatic = true; // SunCasters::twoSidedStatic
    uint32_t treeInstances = 0;

    Scene() = default;
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

namespace detail
{
// Indices of a quad given BL, TL, TR, BR: clockwise on screen is the D3D front.
inline void quadIndices(std::vector<uint16_t>& out, bool front)
{
    constexpr uint16_t cw[6] = {0, 1, 2, 0, 2, 3}, ccw[6] = {0, 2, 1, 0, 3, 2};
    out.insert(out.end(), front ? std::begin(cw) : std::begin(ccw), front ? std::end(cw) : std::end(ccw));
}
inline void corners(float (&out)[4][3], float x0, float y0, float x1, float y1, float z, float tilt)
{
    const float values[4][3] = {{x0, y0, z}, {x0, y1, z + tilt * 0.5f}, {x1, y1, z + tilt}, {x1, y0, z + tilt * 0.5f}};
    std::memcpy(out, values, sizeof(values));
}
inline Vertex32 vertex32(const float (&p)[3], int u, int v)
{
    Vertex32 out{};
    std::memcpy(out.position, p, sizeof(out.position));
    out.tangent[3] = 255; // adds 1/1024 to u
    out.binormal[3] = 0;
    out.uv[0] = out.uv[2] = static_cast<int16_t>(u);
    out.uv[1] = out.uv[3] = static_cast<int16_t>(v);
    return out;
}

inline vk_frame::LevelDraw addQuad(Scene& s, uint32_t vb, float x, float y, float half, float z, float tilt,
    bool front, level_shadow::Mode mode, uint32_t uvOffset)
{
    float p[4][3];
    corners(p, x - half, y - half, x + half, y + half, z, tilt);
    vk_frame::LevelDraw d{};
    d.set = 0;
    d.vb = d.ib = vb;
    d.stride = 32;
    d.baseVertex = static_cast<uint32_t>(s.vertices0[vb].size());
    d.vertexCount = 4;
    d.firstIndex = static_cast<uint32_t>(s.indices0[vb].size());
    d.indexCount = 6;
    d.lod = -1;
    d.uvOffset = uvOffset;
    const bool cutout = mode == level_shadow::Mode::Cutout;
    d.image = cutout ? kAlphaImage : vk_frame::unused;
    d.alphaRef = cutout ? kAlphaRef : 0.f;
    d.mode = static_cast<uint32_t>(mode);
    const int uv[4][2] = {{0, 1024}, {0, 0}, {1024, 0}, {1024, 1024}};
    for (int i = 0; i < 4; ++i)
        s.vertices0[vb].push_back(vertex32(p[i], uv[i][0], uv[i][1]));
    quadIndices(s.indices0[vb], front);
    return d;
}

inline void bone(float* out, float angle, float sx, float sy, float tx, float ty, float tz)
{
    const float c = std::cos(angle), n = std::sin(angle);
    const float rows[12] = {c * sx, -n * sy, 0, tx, n * sx, c * sy, 0, ty, 0, 0, 1, tz};
    std::memcpy(out, rows, sizeof(rows));
}
} // namespace detail

inline void build(Scene& s, Control control)
{
    using level_shadow::Mode;
    using level_shadow::TreeMode;
    const auto removed = [&](Kind k) {
        return static_cast<uint32_t>(control) == static_cast<uint32_t>(Control::RemoveOpaque) + static_cast<uint32_t>(k);
    };
    const auto column = [](int i) { return -7.5f + 3.f * static_cast<float>(i); };
    constexpr float rowY[4] = {6.f, 2.f, -2.f, -6.f};

    const auto item = [&](vk_frame::ItemKind kind, uint32_t index) {
        const auto ordinal = static_cast<uint32_t>(s.items.size());
        s.items.push_back({ordinal, static_cast<uint32_t>(kind), index});
        return ordinal;
    };
    const auto addStatic = [&](vk_frame::LevelDraw d, bool keep) {
        if (!keep)
            return;
        d.ordinal = item(vk_frame::ItemKind::Level, static_cast<uint32_t>(s.statics.size()));
        d.visual = d.ordinal;
        s.statics.push_back(d);
    };

    // Row 0: opaque front, opaque back (drawn: unculled), alternate, cutouts 24, 28 and a culled back face.
    addStatic(detail::addQuad(s, 0, column(0), rowY[0], 1.1f, 0.5f, 1.5f, true, Mode::Opaque, 0),
        !removed(Kind::Opaque));
    addStatic(detail::addQuad(s, 0, column(1), rowY[0], 1.0f, -1.f, 0.8f, false, Mode::Opaque, 0), true);

    // Alternate set: a narrow quad. Set 0 holds a wide one under the same buffer and range.
    const vk_frame::LevelDraw wide =
        detail::addQuad(s, 0, column(2), rowY[0], 1.2f, 0.f, 0.4f, true, Mode::Opaque, 0);
    {
        float p[4][3];
        detail::corners(p, column(2) - 0.4f, rowY[0] - 1.2f, column(2) + 0.4f, rowY[0] + 1.2f, 1.f, 0.4f);
        // Padding so that set 1's range starts at the same elements as the set 0 quad.
        s.vertices1.resize(wide.baseVertex, Vertex12{});
        s.indices1.resize(wide.firstIndex, 0);
        for (const auto& corner : p)
            s.vertices1.push_back({{corner[0], corner[1], corner[2]}});
        detail::quadIndices(s.indices1, true);
        vk_frame::LevelDraw alternate = wide;
        if (control != Control::NormalForAlternate)
        {
            alternate.set = 1;
            alternate.stride = 12;
        }
        addStatic(alternate, !removed(Kind::Alternate));
    }

    vk_frame::LevelDraw cutouts[3] = {
        detail::addQuad(s, 1, column(3), rowY[0], 1.1f, -0.5f, 1.f, true, Mode::Cutout, 24),
        detail::addQuad(s, 1, column(4), rowY[0], 0.9f, 0.7f, -1.f, true, Mode::Cutout, 28),
        detail::addQuad(s, 1, column(5), rowY[0], 1.1f, 0.f, 0.f, control == Control::CulledFacesFront,
            Mode::Cutout, 24)};
    s.twoSidedStatic = control != Control::CullOpaqueStatic;
    for (int i = 0; i < 3; ++i)
    {
        if (control == Control::IgnoreCutout)
            cutouts[i].alphaRef = 0.f;
        addStatic(cutouts[i], i != 0 || !removed(Kind::Cutout));
    }

    // Row 1: trees. A tall quad standing on its instance's base height.
    s.wind = {kWavesImage, 0.7f, 200.f, {0.31f, -0.17f, 0.8f}, {0.5f, 1.3f, 6.f, 0.6f}};
    if (control == Control::NoWind)
    {
        s.wind.setup[2] = 0.f;
        s.wind.setup[3] = 0.f;
        s.wind.velocity = 0.f;
    }
    const auto addTree = [&](TreeMode mode, const std::vector<std::array<float, 3>>& bases, bool front, bool keep) {
        vk_frame::TreeDraw t{};
        float p[4][3];
        detail::corners(p, -0.6f, 0.f, 0.6f, 3.f, 0.f, 0.2f);
        t.level = detail::addQuad(s, 1, 0.f, 0.f, 1.f, 0.f, 0.f, front, Mode::Opaque, 0);
        for (int i = 0; i < 4; ++i)
            std::memcpy(s.vertices0[1][t.level.baseVertex + i].position, p[i], sizeof(p[i]));
        const bool branch = mode == TreeMode::Branch;
        if (branch)
        {
            t.level.mode = static_cast<uint32_t>(Mode::Cutout);
            t.level.uvOffset = 24;
            t.level.image = kAlphaImage;
            t.level.alphaRef = control == Control::IgnoreCutout ? 0.f : kAlphaRef;
        }
        std::vector<float>& rows = s.instances.emplace_back();
        for (const auto& base : bases)
        {
            const float m[16] = {1, 0, 0, base[0], 0, 1, 0, base[1], 0, 0, 1, base[2], 1.f / 1024, 1.f / 1024, 0, 0};
            rows.insert(rows.end(), std::begin(m), std::end(m));
        }
        t.instances = rows.data();
        t.instanceCount = static_cast<uint32_t>(bases.size());
        t.kind = static_cast<uint32_t>(mode);
        if (!keep)
            return;
        t.level.ordinal = item(vk_frame::ItemKind::Tree, static_cast<uint32_t>(s.trees.size()));
        t.level.visual = t.level.ordinal;
        s.treeInstances += t.instanceCount;
        s.trees.push_back(t);
    };
    const float base = rowY[1] - 1.5f;
    addTree(TreeMode::Trunk, {{column(0), base, 0.3f}, {column(1), base, -0.4f}}, true, !removed(Kind::Trunk));
    addTree(TreeMode::Still, {{column(2), base, 0.2f}}, true, !removed(Kind::Still));
    addTree(TreeMode::Branch, {{column(3), base, 0.f}}, true, !removed(Kind::Branch));
    addTree(TreeMode::Still, {{column(5), base, 0.f}}, control == Control::CulledFacesFront, true); // wrong winding

    // Rows 2 and 3: models with 0..4 influences, opaque then with an alpha image.
    detail::quadIndices(s.meshIndices, true);
    const float quad[4][3] = {{-1, -1, 0}, {-1, 1, 0.2f}, {1, 1, 0.4f}, {1, -1, 0.2f}};
    const float uv[4][2] = {{0, 1}, {0, 0}, {1, 0}, {1, 1}};
    for (uint32_t influences = 0; influences < 5; ++influences)
    {
        for (uint32_t v = 0; v < 4; ++v)
        {
            ModelVertex m{};
            std::memcpy(m.position, quad[v], sizeof(m.position));
            std::memcpy(m.uv, uv[v], sizeof(m.uv));
            const float weights[4] = {0.4f, 0.3f, 0.2f, 0.1f};
            for (uint32_t k = 0; influences && k < 4; ++k)
            {
                m.joints[k] = static_cast<uint16_t>((v + k) % kBones);
                m.weights[k] = weights[(v + k) % 4];
            }
            s.meshVertices[influences].push_back(m);
        }
        s.meshes.push_back({100u + influences, s.meshVertices[influences].data(), nullptr,
            static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel), 44, 4, 6, influences,
            influences ? kBones - 1 : 0u});
    }
    for (vk_frame::Mesh& mesh : s.meshes)
        mesh.indices = s.meshIndices.data();

    std::vector<float>& palette = s.palettes.emplace_back(kBones * 12);
    if (control == Control::IdentityPalette)
        for (uint32_t b = 0; b < kBones; ++b)
            detail::bone(palette.data() + b * 12, 0.f, 1.f, 1.f, 0.f, 0.f, 0.f);
    else
    {
        detail::bone(palette.data(), 0.4f, 1.f, 1.f, 0.3f, 0.f, 0.2f);
        detail::bone(palette.data() + 12, 0.f, 0.8f, 0.8f, -0.2f, 0.35f, -0.3f);
        detail::bone(palette.data() + 24, -0.3f, 1.f, 1.f, 0.25f, -0.3f, 0.1f);
        detail::bone(palette.data() + 36, 0.f, 0.6f, 1.2f, 0.f, 0.2f, 0.4f);
    }

    const Matrix cascades[3] = {ortho(1.f / 10, 0.04f, 0.5f), ortho(1.f / 12, 0.03f, 0.45f),
        ortho(1.f / 16, 0.02f, 0.55f)};
    for (uint32_t influences = 0; influences < 5; ++influences)
        for (const bool alpha : {false, true})
        {
            const Kind kind = influences ? (alpha ? Kind::SkinnedAlpha : Kind::Skinned)
                                         : (alpha ? Kind::RigidAlpha : Kind::Rigid);
            // One removal control takes one caster: the first of its kind.
            if (removed(kind) && influences <= 1)
                continue;
            vk_frame::ModelDraw d{};
            d.ordinal = item(vk_frame::ItemKind::Model, static_cast<uint32_t>(s.models[0].size()));
            d.model = 7;
            d.mesh = influences;
            d.indexCount = 6;
            d.vertexCount = 4;
            d.boneCount = influences ? kBones : 0;
            d.palette = influences ? palette.data() : nullptr;
            d.image = alpha ? 0u : vk_frame::unused; // Frame::images
            d.alphaRef = alpha && control != Control::IgnoreCutout ? kAlphaRef : 0.f;
            for (int i = 0; i < 4; ++i)
                d.objectWorld[i * 5] = d.world[i * 5] = 1.f;
            for (uint32_t c = 0; c < 3; ++c)
            {
                const Matrix wvp = translated(cascades[c], column(static_cast<int>(influences)),
                    rowY[alpha ? 3 : 2], 0.f);
                std::memcpy(d.wvp, wvp.data(), sizeof(d.wvp));
                s.models[c].push_back(d);
            }
        }

    {
        vk_frame::ModelDraw d = s.models[0].empty() ? vk_frame::ModelDraw{} : s.models[0].back();
        d.ordinal = item(vk_frame::ItemKind::Model, static_cast<uint32_t>(s.models[0].size()));
        d.mesh = 0;
        d.boneCount = 0;
        d.palette = nullptr;
        d.image = vk_frame::unused;
        d.alphaRef = 0.f;
        for (uint32_t c = 0; c < 3; ++c)
        {
            Matrix wvp = translated(cascades[c], column(5), rowY[2], 0.f);
            if (control != Control::CulledFacesFront)
                wvp[0] = -wvp[0];
            std::memcpy(d.wvp, wvp.data(), sizeof(d.wvp));
            s.models[c].push_back(d);
        }
    }

    s.sun.nearEdge = kNearEdge;
    s.sun.farEdge = kFarEdge;
    for (uint32_t c = 0; c < 3; ++c)
    {
        vk_frame::CasterGraph& g = s.sun.cascades[c];
        std::memcpy(g.transform, cascades[c].data(), sizeof(g.transform));
        if (control == Control::ShiftMatrix)
        {
            const float shift = 32.f / static_cast<float>(c < 2 ? kNearEdge : kFarEdge);
            g.transform[12] += shift;
            for (vk_frame::ModelDraw& d : s.models[c])
                d.wvp[12] += shift;
        }
        g.order = {s.items.data(), static_cast<uint32_t>(s.items.size()), 0};
        g.statics = s.statics.data();
        g.trees = s.trees.data();
        g.models = s.models[c].data();
        g.staticCount = static_cast<uint32_t>(s.statics.size());
        g.treeCount = static_cast<uint32_t>(s.trees.size());
        g.modelCount = static_cast<uint32_t>(s.models[c].size());
        g.treeInstances = s.treeInstances;
    }

    s.level.bytes = sizeof(s.level);
    s.level.worldGeneration = 1;
    for (uint32_t i = 0; i < 2; ++i)
    {
        s.vertexSources[0][i] = {reinterpret_cast<const uint8_t*>(s.vertices0[i].data()), static_cast<uint32_t>(s.vertices0[i].size()), 32};
        s.indexSources[0][i] = {s.indices0[i].data(), static_cast<uint32_t>(s.indices0[i].size())};
    }
    s.vertexSources[1][0] = {reinterpret_cast<const uint8_t*>(s.vertices1.data()), static_cast<uint32_t>(s.vertices1.size()), 12};
    s.indexSources[1][0] = {s.indices1.data(), static_cast<uint32_t>(s.indices1.size())};
    s.level.sets[0] = {s.vertexSources[0], s.indexSources[0], 2, 2};
    s.level.sets[1] = {s.vertexSources[1], s.indexSources[1], 1, 1};
}

struct Tolerance
{
    double baseCodes = 0, gradientPx = 0, treeCodes = 0, edgePx = 0, alphaBand = 0, maxUnscored = 0;
    uint32_t minControlPixels = 0;
};
inline bool load(const std::string& path, Tolerance& out)
{
    std::ifstream file(path);
    std::map<std::string, double> values;
    for (std::string line; std::getline(file, line);)
    {
        if (line.empty() || line[0] == '#')
            continue;
        const size_t space = line.find(' ');
        if (space == std::string::npos)
            return false;
        values[line.substr(0, space)] = std::stod(line.substr(space + 1));
    }
    if (values.size() != 7)
        return false;
    out = {values["base_codes"], values["gradient_px"], values["tree_codes"], values["edge_px"], values["alpha_band"],
        values["max_unscored_fraction"], static_cast<uint32_t>(values["min_control_pixels"])};
    return out.baseCodes > 0 && out.edgePx > 0 && out.alphaBand > 0 && out.maxUnscored > 0 && out.minControlPixels > 0;
}

struct Expected
{
    uint32_t edge = 0;
    std::vector<uint32_t> code;    // D24 code, 0xFFFFFF where nothing is drawn
    std::vector<uint32_t> allowed; // tolerance in codes
    std::vector<uint8_t> scored;   // 0 near a triangle edge or the alpha threshold
    std::vector<uint8_t> kind;     // Kind of the surface at the pixel, or kNoKind
    std::vector<uint32_t> base;    // allowed without the tree_codes allowance
    uint32_t covered = 0, unscored = 0;
};

namespace detail
{
struct Point
{
    float x, y, z; // clip space, w = 1
    float u, v;
};
inline Point project(const float* p, const float* m, float u, float v)
{
    float c[4];
    for (int j = 0; j < 4; ++j)
        c[j] = p[0] * m[j] + p[1] * m[4 + j] + p[2] * m[8 + j] + m[12 + j];
    return {c[0] / c[3], c[1] / c[3], c[2] / c[3], u, v};
}

// Bilinear wrap sample of the alpha channel.
inline float alphaAt(const Texture& t, double u, double v)
{
    const double x = u * kTextureEdge - 0.5, y = v * kTextureEdge - 0.5;
    const double fx = x - std::floor(x), fy = y - std::floor(y);
    const auto texel = [&](double tx, double ty) {
        const int e = kTextureEdge;
        const int ix = ((static_cast<int>(tx) % e) + e) % e, iy = ((static_cast<int>(ty) % e) + e) % e;
        return t.texels[(static_cast<size_t>(iy) * e + ix) * 4 + 3] / 255.0;
    };
    const double x0 = std::floor(x), y0 = std::floor(y);
    return static_cast<float>((texel(x0, y0) * (1 - fx) + texel(x0 + 1, y0) * fx) * (1 - fy) +
        (texel(x0, y0 + 1) * (1 - fx) + texel(x0 + 1, y0 + 1) * fx) * fy);
}

// Two buffers bound every pixel: "inside" takes triangles shrunk by edgePx,
// "outside" takes them grown by edgePx. Where they disagree, or the alpha test
// is inside the band, the pixel is not scored.
struct Raster
{
    Expected out;
    std::vector<double> loose; // nearest depth any grown or uncertain triangle could write
    std::vector<uint8_t> looseKind;
    const Tolerance& tolerance;

    Raster(uint32_t edge, const Tolerance& t) : tolerance(t)
    {
        out.edge = edge;
        const size_t n = static_cast<size_t>(edge) * edge;
        out.code.assign(n, 0xFFFFFFu);
        out.allowed.assign(n, static_cast<uint32_t>(t.baseCodes));
        out.scored.assign(n, 1);
        loose.assign(n, 16777215.0);
        looseKind.assign(n, kNoKind);
        out.kind.assign(n, kNoKind);
        out.base = out.allowed;
    }

    void triangle(const Point (&p)[3], bool cullBack, const Texture* alpha, float alphaRef, Kind kind)
    {
        const bool tree = kind == Kind::Trunk || kind == Kind::Still || kind == Kind::Branch;
        double sx[3], sy[3], z[3];
        for (int i = 0; i < 3; ++i)
        {
            sx[i] = (p[i].x * 0.5 + 0.5) * out.edge;
            sy[i] = (0.5 - p[i].y * 0.5) * out.edge;
            z[i] = p[i].z * 16777215.0;
        }
        const double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
        if (area == 0 || (cullBack && area < 0)) // positive: clockwise on screen, the D3D front
            return;
        const double dzdx = ((z[1] - z[0]) * (sy[2] - sy[0]) - (z[2] - z[0]) * (sy[1] - sy[0])) / area;
        const double dzdy = ((z[2] - z[0]) * (sx[1] - sx[0]) - (z[1] - z[0]) * (sx[2] - sx[0])) / area;
        const double slope = std::abs(dzdx) + std::abs(dzdy);
        const double base = tolerance.baseCodes + tolerance.gradientPx * slope;
        const double allowed = base + (tree ? tolerance.treeCodes : 0);

        const auto clampPixel = [&](double value) {
            return static_cast<int>(std::clamp(value, 0.0, static_cast<double>(out.edge - 1)));
        };
        const int x0 = clampPixel(std::floor(std::min({sx[0], sx[1], sx[2]}) - 1));
        const int x1 = clampPixel(std::ceil(std::max({sx[0], sx[1], sx[2]}) + 1));
        const int y0 = clampPixel(std::floor(std::min({sy[0], sy[1], sy[2]}) - 1));
        const int y1 = clampPixel(std::ceil(std::max({sy[0], sy[1], sy[2]}) + 1));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                const double px = x + 0.5, py = y + 0.5;
                double weight[3], nearest = 1e30;
                for (int i = 0; i < 3; ++i)
                {
                    const int a = (i + 1) % 3, b = (i + 2) % 3;
                    const double ex = sx[b] - sx[a], ey = sy[b] - sy[a];
                    const double cross = ex * (py - sy[a]) - ey * (px - sx[a]);
                    weight[i] = cross / area;
                    const double distance = cross * (area > 0 ? 1 : -1) / std::hypot(ex, ey);
                    nearest = std::min(nearest, distance);
                }
                if (nearest < -tolerance.edgePx)
                    continue;
                const double depth = z[0] * weight[0] + z[1] * weight[1] + z[2] * weight[2];
                bool certain = nearest > tolerance.edgePx;
                if (alpha)
                {
                    const double u = p[0].u * weight[0] + p[1].u * weight[1] + p[2].u * weight[2];
                    const double v = p[0].v * weight[0] + p[1].v * weight[1] + p[2].v * weight[2];
                    const float value = alphaAt(*alpha, u, v) - alphaRef;
                    if (value < -tolerance.alphaBand)
                        continue;
                    // alphaRef 0 keeps every texel: no threshold to be near.
                    if (alphaRef > 0 && value < tolerance.alphaBand)
                        certain = false;
                }
                if (depth < 0 || depth > 16777215.0)
                    continue;
                const size_t at = static_cast<size_t>(y) * out.edge + x;
                if (depth < loose[at])
                {
                    loose[at] = depth;
                    looseKind[at] = static_cast<uint8_t>(kind);
                }
                const auto code = static_cast<uint32_t>(std::llround(depth));
                if (certain && code <= out.code[at])
                {
                    out.code[at] = code;
                    out.allowed[at] = static_cast<uint32_t>(std::ceil(allowed));
                    out.base[at] = static_cast<uint32_t>(std::ceil(base));
                    out.kind[at] = static_cast<uint8_t>(kind);
                }
            }
    }

    Expected finish()
    {
        for (size_t i = 0; i < out.code.size(); ++i)
        {
            const bool drawn = loose[i] < 16777215.0;
            out.covered += drawn;
            // Unscored when an uncertain triangle could be nearer than the certain result.
            if (drawn && loose[i] + out.allowed[i] < out.code[i])
            {
                out.scored[i] = 0;
                out.kind[i] = looseKind[i];
                ++out.unscored;
            }
        }
        return std::move(out);
    }
};

inline float saturate(float v) { return std::clamp(v, 0.f, 1.f); }

// level_shadow_tree_shader.h, VSMain, without the final transform.
inline void treeWorld(const vk_frame::Wind& wind, level_shadow::TreeMode mode, const float* position,
    const float* rows, float tcY, float (&world)[3])
{
    for (int r = 0; r < 3; ++r)
        world[r] = rows[r * 4] * position[0] + rows[r * 4 + 1] * position[1] + rows[r * 4 + 2] * position[2] +
            rows[r * 4 + 3];
    if (mode == level_shadow::TreeMode::Still)
        return;
    const float row1w = rows[7], height = world[1] - row1w;
    const float radians = -wind.direction + 1.57079f;
    const float dx = std::cos(radians), dz = std::sin(radians);
    const float speed = std::max(wind.setup[3], saturate(wind.velocity * 0.001f));
    const float phase = row1w + wind.anim[2] * wind.setup[1];
    const float wave = (std::cos(phase) * std::sin(phase * 5.f) + 0.5f) * wind.setup[2];
    const float windSpeed = saturate(saturate(std::sqrt(speed * 1.66f)) * 1.5f);
    float bend = windSpeed * 0.006f * saturate(1.f - height * 0.005f);
    bend *= height * height * wave * windSpeed;
    const float trunk[3] = {bend * dx, bend * dz, saturate((wave + 1.f) * 0.5f)};
    if (mode == level_shadow::TreeMode::Trunk)
    {
        world[0] += trunk[0];
        world[2] += trunk[1];
        return;
    }
    const float flow[3] = {kWaves[0] / 255.f, kWaves[1] / 255.f, kWaves[2] / 255.f};
    float motion[3] = {flow[0] * 2 - 1, flow[1] * 2 - 1, flow[1] * 2 - 1};
    const float gust = trunk[2] * std::clamp(height * 0.1f, 1.f, 2.5f);
    motion[0] = motion[0] * gust + flow[2] * dx;
    motion[2] = motion[2] * gust + flow[2] * dz;
    motion[1] *= saturate(height * 0.1f);
    for (float& m : motion)
        m *= (1.f - tcY) * speed;
    world[0] += motion[0] + trunk[0];
    world[1] += motion[1];
    world[2] += motion[2] + trunk[1];
}

// level_shadow_model_shader.h, VSMain, without the final transform.
inline void skin(const ModelVertex& v, const float* palette, uint32_t influences, float (&local)[3])
{
    if (!influences)
    {
        std::memcpy(local, v.position, sizeof(local));
        return;
    }
    float rows[12]{};
    for (int i = 0; i < 12; ++i)
    {
        const auto at = [&](int k) { return palette[v.joints[k] * 12 + i]; };
        if (influences == 1)
            rows[i] = at(0);
        else if (influences == 2)
            rows[i] = at(0) + (at(1) - at(0)) * v.weights[1];
        else
            for (uint32_t k = 0; k < influences; ++k)
                rows[i] += at(static_cast<int>(k)) * v.weights[k];
    }
    for (int r = 0; r < 3; ++r)
        local[r] = rows[r * 4] * v.position[0] + rows[r * 4 + 1] * v.position[1] + rows[r * 4 + 2] * v.position[2] +
            rows[r * 4 + 3];
}
} // namespace detail

// Expected depth of one cascade of a built scene.
inline Expected expect(const Scene& s, uint32_t cascade, const Tolerance& tolerance)
{
    const vk_frame::CasterGraph& g = s.sun.cascades[cascade];
    const Texture alpha = alphaTexture();
    detail::Raster raster(cascade < 2 ? s.sun.nearEdge : s.sun.farEdge, tolerance);
    for (uint32_t i = 0; i < g.order.count; ++i)
    {
        const vk_frame::PassItem& item = g.order.items[i];
        const auto kind = static_cast<vk_frame::ItemKind>(item.kind);
        if (kind == vk_frame::ItemKind::Level)
        {
            const vk_frame::LevelDraw& d = g.statics[item.index];
            const bool cutout = d.mode == static_cast<uint32_t>(level_shadow::Mode::Cutout);
            const vk_frame::LevelSet& set = s.level.sets[d.set];
            const uint8_t* vertices = set.vertices[d.vb].data;
            for (uint32_t t = 0; t < d.indexCount; t += 3)
            {
                detail::Point p[3];
                for (uint32_t k = 0; k < 3; ++k)
                {
                    const uint8_t* v = vertices +
                        size_t(d.baseVertex + set.indices[d.ib].data[d.firstIndex + t + k]) * d.stride;
                    float position[3], u = 0, w = 0;
                    std::memcpy(position, v, sizeof(position));
                    if (cutout)
                    {
                        int16_t uv[2];
                        std::memcpy(uv, v + d.uvOffset, sizeof(uv));
                        u = (uv[0] + v[19] / 255.f) / 1024.f; // tangent.w
                        w = (uv[1] + v[23] / 255.f) / 1024.f; // binormal.w
                    }
                    p[k] = detail::project(position, g.transform, u, w);
                }
                // Opaque level casters are unculled under r_smap_2side; cutouts cull back faces.
                raster.triangle(p, cutout || !s.twoSidedStatic, cutout ? &alpha : nullptr, d.alphaRef,
                    cutout ? Kind::Cutout : d.set ? Kind::Alternate : Kind::Opaque);
            }
        }
        else if (kind == vk_frame::ItemKind::Tree)
        {
            const vk_frame::TreeDraw& tree = g.trees[item.index];
            const vk_frame::LevelDraw& d = tree.level;
            const auto mode = static_cast<level_shadow::TreeMode>(tree.kind);
            const bool branch = mode == level_shadow::TreeMode::Branch;
            const vk_frame::LevelSet& set = s.level.sets[d.set];
            const uint8_t* vertices = set.vertices[d.vb].data;
            for (uint32_t n = 0; n < tree.instanceCount; ++n)
                for (uint32_t t = 0; t < d.indexCount; t += 3)
                {
                    detail::Point p[3];
                    for (uint32_t k = 0; k < 3; ++k)
                    {
                        const uint8_t* v = vertices +
                            size_t(d.baseVertex + set.indices[d.ib].data[d.firstIndex + t + k]) * d.stride;
                        float position[3], world[3], u = 0, w = 0;
                        std::memcpy(position, v, sizeof(position));
                        const float* rows = tree.instances + n * 16;
                        if (branch)
                        {
                            int16_t uv[2];
                            std::memcpy(uv, v + d.uvOffset, sizeof(uv));
                            u = uv[0] * rows[12];
                            w = uv[1] * rows[13];
                        }
                        detail::treeWorld(s.wind, mode, position, rows, w, world);
                        p[k] = detail::project(world, g.transform, u, w);
                    }
                    raster.triangle(p, true, branch ? &alpha : nullptr, d.alphaRef,
                        branch ? Kind::Branch : mode == level_shadow::TreeMode::Trunk ? Kind::Trunk : Kind::Still);
                }
        }
        else
        {
            const vk_frame::ModelDraw& d = g.models[item.index];
            const vk_frame::Mesh& mesh = s.meshes[d.mesh];
            const auto* vertices = static_cast<const ModelVertex*>(mesh.vertices);
            const bool cut = d.image != vk_frame::unused;
            for (uint32_t t = 0; t < d.indexCount; t += 3)
            {
                detail::Point p[3];
                for (uint32_t k = 0; k < 3; ++k)
                {
                    const ModelVertex& v = vertices[mesh.indices[d.firstIndex + t + k]];
                    float local[3];
                    detail::skin(v, d.palette, mesh.influences, local);
                    p[k] = detail::project(local, d.wvp, v.uv[0], v.uv[1]);
                }
                raster.triangle(p, true, cut ? &alpha : nullptr, d.alphaRef,
                    mesh.influences ? (cut ? Kind::SkinnedAlpha : Kind::Skinned)
                                    : (cut ? Kind::RigidAlpha : Kind::Rigid));
            }
        }
    }
    return raster.finish();
}

// Scored pixels of measured (D24 codes, low 24 bits) outside the tolerance.
inline uint32_t wrongPixels(const Expected& expected, const uint32_t* measured)
{
    uint32_t wrong = 0;
    for (size_t i = 0; i < expected.code.size(); ++i)
    {
        if (!expected.scored[i])
            continue;
        const int64_t delta = int64_t(measured[i] & 0xFFFFFFu) - int64_t(expected.code[i]);
        // Background is the clear value and must be exact.
        const uint32_t allowed = expected.code[i] == 0xFFFFFFu ? 0u : expected.allowed[i];
        wrong += std::llabs(delta) > allowed;
    }
    return wrong;
}
} // namespace sun_fixture
