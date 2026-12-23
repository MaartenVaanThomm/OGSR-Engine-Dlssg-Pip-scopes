#pragma once
// Synthetic local-light scene and its CPU expectation: shadow maps for the
// shadowed volumes and the accumulated light over a flat synthetic G-buffer.
// Static opaque casters of local lights are back-culled in R4, unlike the sun's:
// R2FLAG_SMAP_LIGHTS_2SIDE is off by default (xrRender_console.cpp:256,
// blender_deffer_flat.cpp:90) and the phase sets CULL_CCW
// (r4_rendertarget_phase_smap_S.cpp:23).
// Nothing here reads a GPU pass. The expected values restate the raster rules of
// the DX12 host (r5_native_shadow_pipeline.h at d1c6ee9f0: local opaque BACK,
// clockwise front, depth LESS_EQUAL, no bias), the samplers of
// r5_native_deferred.h:1544-1575 and the PSAccum math of level_deferred_shader.h.
// Standard library, vk_frame.h and level_local.h only, so tests/ can check it.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "../../../../../ogsr_engine/Include/vk_frame.h"

namespace local_fixture
{
constexpr uint32_t kWidth = 256, kHeight = 192;
constexpr uint32_t kBackgroundColumns = 12; // left strip with object id 0
constexpr uint32_t kArrayEdge = 1536, kAtlasEdge = 3072;
constexpr uint32_t kTextureEdge = 64;
constexpr uint32_t kAlphaImage = 0;            // level texture ID
constexpr uint32_t kCookieA = 0, kCookieB = 1; // Frame::images
constexpr float kAlphaRef = 0.5f;
constexpr float kReceiverZ = 5.f;
constexpr float kProjectionX = 1.f, kProjectionY = 4.f / 3.f;
constexpr uint32_t kVolumes = 4, kLights = 5;

// Planted faults. Each must be detected by the comparison.
enum class Control : uint32_t
{
    None,
    // Shadow maps.
    SunCull,        // static opaque drawn unculled, as the sun pass does
    RemoveCaster,   // the front opaque quad of volume 0
    SwapSlices,     // volumes 0 and 1 rendered into each other's layer
    // Accumulation.
    NoLocalShadows, // localWords[0] = 0
    RowMatrices,    // shadow and lmap rows uploaded untransposed
    SwapCookie,     // useCookie2 inverted
    ReversedTriangle, // the fullscreen triangle wound the wrong way: culled, nothing drawn
    Count
};
inline const char* name(Control c)
{
    static constexpr const char* names[] = {"none", "sun_cull", "remove_caster", "swap_slices", "no_local_shadows",
        "row_matrices", "swap_cookie",
        "reversed_triangle"};
    static_assert(std::size(names) == static_cast<size_t>(Control::Count));
    return names[static_cast<uint32_t>(c)];
}
inline bool shadowControl(Control c) { return c == Control::SunCull || c == Control::RemoveCaster || c == Control::SwapSlices; }

struct Vertex32
{
    float position[3];
    uint8_t pad[4];
    uint8_t tangent[4], binormal[4];
    int16_t uv[4];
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

struct Texture // RGBA8, one mip, kTextureEdge square
{
    std::vector<uint8_t> texels;
};
inline Texture halves(const uint8_t (&left)[4], const uint8_t (&right)[4])
{
    Texture t;
    for (uint32_t y = 0; y < kTextureEdge; ++y)
        for (uint32_t x = 0; x < kTextureEdge; ++x)
        {
            const uint8_t* c = x < kTextureEdge / 2 ? left : right;
            t.texels.insert(t.texels.end(), c, c + 4);
        }
    return t;
}
constexpr uint8_t kOpaque[4] = {255, 255, 255, 255}, kClear[4] = {255, 255, 255, 0};
constexpr uint8_t kCookieLeft[4] = {255, 200, 150, 255}, kCookieRight[4] = {100, 255, 200, 255};
constexpr uint8_t kCookieSolid[4] = {180, 180, 255, 255};
inline Texture alphaTexture() { return halves(kOpaque, kClear); }
inline Texture cookieTexture(uint32_t image)
{
    return image == kCookieA ? halves(kCookieLeft, kCookieRight) : halves(kCookieSolid, kCookieSolid);
}

using Matrix = std::array<float, 16>; // row-major, row vectors
inline Matrix multiply(const Matrix& a, const Matrix& b)
{
    Matrix out{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k)
                out[i * 4 + j] += a[i * 4 + k] * b[k * 4 + j];
    return out;
}
// A light at (x, y, z) looking along +z, x right and y up.
inline Matrix lightClip(float x, float y, float z, float focal)
{
    constexpr float nearZ = 0.1f, farZ = 20.f, a = farZ / (farZ - nearZ), b = -nearZ * a;
    Matrix m{};
    m[0] = m[5] = focal;
    m[10] = a;
    m[11] = 1.f;
    m[12] = -x * focal;
    m[13] = -y * focal;
    m[14] = b - a * z;
    m[15] = -z;
    return m;
}

struct Scene
{
    std::vector<Vertex32> vertices0;
    std::vector<uint16_t> indices0;
    std::vector<Vertex12> vertices1;
    std::vector<uint16_t> indices1;
    vk_game::VertexSource vertexSources[2]{};
    vk_game::IndexSource indexSources[2]{};
    vk_frame::LevelBuffers level{};

    std::vector<vk_frame::LevelDraw> statics[kVolumes];
    std::vector<vk_frame::ModelDraw> models[kVolumes];
    std::vector<vk_frame::PassItem> items[kVolumes];
    std::vector<ModelVertex> meshVertices;
    std::vector<uint16_t> meshIndices{0, 1, 2, 0, 2, 3};
    vk_frame::Mesh mesh{};

    vk_frame::LocalVolume volumes[kVolumes]{};
    vk_frame::LocalShadows local{};
    level_lighting::Light lights[kLights]{};

    Scene() = default;
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

namespace detail
{
// BL, TL, TR, BR: clockwise on screen as the light sees it, the D3D front.
inline void corners(float (&out)[4][3], float x0, float y0, float x1, float y1, float z)
{
    const float values[4][3] = {{x0, y0, z}, {x0, y1, z}, {x1, y1, z}, {x1, y0, z}};
    std::memcpy(out, values, sizeof(values));
}
inline void quadIndices(std::vector<uint16_t>& out, bool front)
{
    constexpr uint16_t cw[6] = {0, 1, 2, 0, 2, 3}, ccw[6] = {0, 2, 1, 0, 3, 2};
    out.insert(out.end(), front ? std::begin(cw) : std::begin(ccw), front ? std::end(cw) : std::end(ccw));
}
inline vk_frame::LevelDraw addQuad(Scene& s, float x0, float y0, float x1, float y1, float z, bool front,
    level_shadow::Mode mode, uint32_t uvOffset)
{
    float p[4][3];
    corners(p, x0, y0, x1, y1, z);
    vk_frame::LevelDraw d{};
    d.stride = 32;
    d.baseVertex = static_cast<uint32_t>(s.vertices0.size());
    d.vertexCount = 4;
    d.firstIndex = static_cast<uint32_t>(s.indices0.size());
    d.indexCount = 6;
    d.lod = -1;
    d.uvOffset = uvOffset;
    const bool cutout = mode == level_shadow::Mode::Cutout;
    d.image = cutout ? kAlphaImage : vk_frame::unused;
    d.alphaRef = cutout ? kAlphaRef : 0.f;
    d.mode = static_cast<uint32_t>(mode);
    constexpr int uv[4][2] = {{0, 1024}, {0, 0}, {1024, 0}, {1024, 1024}};
    for (int i = 0; i < 4; ++i)
    {
        Vertex32 v{};
        std::memcpy(v.position, p[i], sizeof(v.position));
        v.tangent[3] = 255; // adds 1/1024 to u
        v.uv[0] = v.uv[2] = static_cast<int16_t>(uv[i][0]);
        v.uv[1] = v.uv[3] = static_cast<int16_t>(uv[i][1]);
        s.vertices0.push_back(v);
    }
    quadIndices(s.indices0, front);
    return d;
}
inline level_lighting::Light light(level_lighting::Kind kind, uint32_t shadow, const float (&position)[3], float range,
    const float (&color)[3], float specular)
{
    level_lighting::Light l{};
    std::memcpy(l.position, position, sizeof(l.position));
    std::memcpy(l.color, color, sizeof(l.color));
    l.kind = kind;
    l.shadow = shadow;
    l.range = range;
    l.invRange2 = 1.f / ((.95f * range) * (.95f * range));
    l.specular = specular;
    l.lod = 1.f;
    if (kind != level_lighting::Kind::Point)
    {
        l.direction[2] = 1.f;
        l.cosHalf = std::cos(0.7853981634f); // 45 degree half angle
    }
    return l;
}
} // namespace detail

inline void build(Scene& s)
{
    using level_lighting::Kind;
    using level_shadow::Mode;
    const auto item = [&](uint32_t volume, vk_frame::ItemKind kind, uint32_t index) {
        const auto ordinal = static_cast<uint32_t>(s.items[volume].size());
        s.items[volume].push_back({ordinal, static_cast<uint32_t>(kind), index});
        return ordinal;
    };
    const auto addStatic = [&](uint32_t volume, vk_frame::LevelDraw d) {
        d.ordinal = d.visual = item(volume, vk_frame::ItemKind::Level, static_cast<uint32_t>(s.statics[volume].size()));
        s.statics[volume].push_back(d);
    };

    // Volume 0: front quad, back-facing quad (culled for local lights), alternate mesh.
    addStatic(0, detail::addQuad(s, -2.2f, 0.2f, -1.4f, 1.0f, 3.f, true, Mode::Opaque, 0));
    addStatic(0, detail::addQuad(s, -1.0f, 0.2f, -0.2f, 1.0f, 3.f, false, Mode::Opaque, 0));
    {
        // Set 0 holds a wide quad under the same range; set 1 the narrow one.
        vk_frame::LevelDraw d = detail::addQuad(s, -2.6f, -1.3f, -0.6f, 0.0f, 3.f, true, Mode::Opaque, 0);
        float p[4][3];
        detail::corners(p, -2.2f, -1.0f, -1.4f, -0.2f, 3.f);
        s.vertices1.resize(d.baseVertex, Vertex12{});
        s.indices1.resize(d.firstIndex, 0);
        for (const auto& corner : p)
            s.vertices1.push_back({{corner[0], corner[1], corner[2]}});
        detail::quadIndices(s.indices1, true);
        d.set = 1;
        d.stride = 12;
        addStatic(0, d);
    }
    // Volume 1: cutout quad and a rigid model. Volume 2: one quad. Volume 3: nothing.
    addStatic(1, detail::addQuad(s, 0.6f, 0.5f, 1.8f, 1.5f, 3.f, true, Mode::Cutout, 24));
    addStatic(2, detail::addQuad(s, -0.4f, -1.8f, 0.4f, -1.2f, 3.f, true, Mode::Opaque, 0));
    {
        float p[4][3];
        detail::corners(p, 1.6f, -0.7f, 2.4f, 0.1f, 3.f);
        for (const auto& corner : p)
        {
            ModelVertex v{};
            std::memcpy(v.position, corner, sizeof(v.position));
            s.meshVertices.push_back(v);
        }
        s.mesh = {100, s.meshVertices.data(), s.meshIndices.data(),
            static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel), 44, 4, 6, 0, 0};
    }

    const float lightPosition[kLights][3] = {{-1.2f, 0.f, 1.f}, {1.2f, 0.3f, 1.f}, {0.f, -1.f, 1.f}, {0.f, 1.5f, 1.f},
        {0.5f, 0.5f, 3.5f}};
    const float color[kLights][3] = {{0.9f, 0.7f, 0.5f}, {0.4f, 0.8f, 0.9f}, {0.8f, 0.3f, 0.3f}, {0.7f, 0.7f, 0.7f},
        {0.2f, 0.5f, 0.2f}};
    s.lights[0] = detail::light(Kind::Spot, 1, lightPosition[0], 8.f, color[0], 0.3f);
    s.lights[1] = detail::light(Kind::Spot, 1, lightPosition[1], 8.f, color[1], 0.6f);
    s.lights[2] = detail::light(Kind::OmniFace, 1, lightPosition[2], 8.f, color[2], 0.2f);
    s.lights[3] = detail::light(Kind::Spot, 1, lightPosition[3], 8.f, color[3], 0.3f);
    s.lights[4] = detail::light(Kind::Point, 0, lightPosition[4], 4.f, color[4], 0.3f);

    constexpr uint32_t edge[kVolumes] = {1024, 1536, 1024, 1280};
    constexpr uint32_t cookie[kVolumes] = {kCookieA, kCookieB, vk_frame::unused, kCookieA};
    for (uint32_t v = 0; v < kVolumes; ++v)
    {
        vk_frame::LocalVolume& out = s.volumes[v];
        const float focal = s.lights[v].kind == Kind::OmniFace ? 1.f : 0.7002075f; // 1 / tan(55 degrees)
        const Matrix clip = lightClip(lightPosition[v][0], lightPosition[v][1], lightPosition[v][2], focal);
        std::memcpy(out.graph.transform, clip.data(), sizeof(out.graph.transform));
        float adjust[16];
        Matrix matrix;
        level_local::detail::texelAdjust(edge[v], true, adjust);
        std::memcpy(matrix.data(), adjust, sizeof(adjust));
        const Matrix shadow = multiply(clip, matrix);
        level_local::detail::texelAdjust(edge[v], false, adjust, kAtlasEdge);
        std::memcpy(matrix.data(), adjust, sizeof(adjust));
        const Matrix lmap = multiply(clip, matrix);
        std::memcpy(out.shadow, shadow.data(), sizeof(out.shadow));
        std::memcpy(out.lmap, lmap.data(), sizeof(out.lmap));
        out.light = v;
        out.edge = edge[v];
        out.cookie = cookie[v];
    }
    for (uint32_t v = 0; v < kVolumes; ++v)
    {
        if (v == 1)
        {
            vk_frame::ModelDraw d{};
            d.ordinal = item(v, vk_frame::ItemKind::Model, 0);
            d.model = 7;
            d.indexCount = 6;
            d.vertexCount = 4;
            d.image = vk_frame::unused;
            for (int i = 0; i < 4; ++i)
                d.objectWorld[i * 5] = d.world[i * 5] = 1.f;
            std::memcpy(d.wvp, s.volumes[v].graph.transform, sizeof(d.wvp));
            s.models[v].push_back(d);
        }
        vk_frame::CasterGraph& g = s.volumes[v].graph;
        g.order = {s.items[v].data(), static_cast<uint32_t>(s.items[v].size()), 0};
        g.statics = s.statics[v].data();
        g.models = s.models[v].data();
        g.staticCount = static_cast<uint32_t>(s.statics[v].size());
        g.modelCount = static_cast<uint32_t>(s.models[v].size());
    }
    s.local = {s.volumes, kVolumes, kAtlasEdge, kArrayEdge, 1024};

    s.level.bytes = sizeof(s.level);
    s.level.worldGeneration = 1;
    s.vertexSources[0] = {reinterpret_cast<const uint8_t*>(s.vertices0.data()), static_cast<uint32_t>(s.vertices0.size()), 32};
    s.indexSources[0] = {s.indices0.data(), static_cast<uint32_t>(s.indices0.size())};
    s.vertexSources[1] = {reinterpret_cast<const uint8_t*>(s.vertices1.data()), static_cast<uint32_t>(s.vertices1.size()), 12};
    s.indexSources[1] = {s.indices1.data(), static_cast<uint32_t>(s.indices1.size())};
    s.level.sets[0] = {&s.vertexSources[0], &s.indexSources[0], 1, 1};
    s.level.sets[1] = {&s.vertexSources[1], &s.indexSources[1], 1, 1};
}

// ---- G-buffer of the flat receiver. View and world coincide. ----
constexpr uint8_t kAlbedoGloss[4] = {200, 150, 100, 128};
constexpr float kNormal[3] = {0.f, 0.f, -1.f};
constexpr float kNormalEncoded[2] = {1.f, 1.f}; // level_gbuffer EncodeNormal(0, 0, -1)
constexpr uint32_t kSurfaceWord = 0x441fe000u;  // PackSurface(hemi 1, material 0)
constexpr float kResponse[4] = {0.5f, 0.5f, 0.f, 0.f};
inline uint32_t objectId(uint32_t x) { return x < kBackgroundColumns ? 0u : 1u; }

struct Tolerance
{
    double baseCodes = 0, gradientPx = 0, edgePx = 0, alphaBand = 0, compareCodes = 0;
    double absolute = 0, relative = 0, filter = 0, maxUnscored = 0;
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
    if (values.size() != 10)
        return false;
    out = {values["base_codes"], values["gradient_px"], values["edge_px"], values["alpha_band"], values["compare_codes"],
        values["light_absolute"], values["light_relative"], values["light_filter"], values["max_unscored_fraction"],
        static_cast<uint32_t>(values["min_control_pixels"])};
    return out.edgePx > 0 && out.absolute > 0 && out.maxUnscored > 0 && out.minControlPixels > 0;
}

// ---- Expected shadow layer: D24 codes of one volume, edge x edge. ----
constexpr uint32_t kClearCode = 0xffffffu;
struct ShadowLayer
{
    uint32_t edge = 0;
    std::vector<uint32_t> code;   // kClearCode where nothing is drawn
    std::vector<float> slope;     // codes per pixel
    std::vector<uint8_t> scored;  // 0 near an edge or at an alpha threshold
};
inline float bilinearAlpha(const Texture& t, double u, double v)
{
    const double x = u * kTextureEdge - 0.5, y = v * kTextureEdge - 0.5;
    const double fx = x - std::floor(x), fy = y - std::floor(y);
    const auto at = [&](double px, double py) {
        const auto wrap = [](double c) {
            const int n = static_cast<int>(kTextureEdge);
            return static_cast<uint32_t>(((static_cast<int>(std::floor(c)) % n) + n) % n);
        };
        return t.texels[(wrap(py) * kTextureEdge + wrap(px)) * 4 + 3] / 255.0;
    };
    return static_cast<float>((at(x, y) * (1 - fx) + at(x + 1, y) * fx) * (1 - fy) +
        (at(x, y + 1) * (1 - fx) + at(x + 1, y + 1) * fx) * fy);
}

struct ClipVertex
{
    double x, y, z, w, u, v;
};
inline void raster(ShadowLayer& out, const ClipVertex (&tri)[3], bool cull, const Texture* alpha,
    const Tolerance& tolerance)
{
    double px[3], py[3], z[3], iw[3];
    for (int i = 0; i < 3; ++i)
    {
        iw[i] = 1.0 / tri[i].w; // every fixture vertex is in front of the light
        px[i] = (tri[i].x * iw[i] + 1.0) * 0.5 * out.edge;
        py[i] = (1.0 - tri[i].y * iw[i]) * 0.5 * out.edge;
        z[i] = tri[i].z * iw[i];
    }
    const double area = (px[1] - px[0]) * (py[2] - py[0]) - (py[1] - py[0]) * (px[2] - px[0]);
    if (area == 0 || (cull && area < 0)) // clockwise on screen is positive here
        return;
    const double dzdx = ((z[1] - z[0]) * (py[2] - py[0]) - (z[2] - z[0]) * (py[1] - py[0])) / area;
    const double dzdy = ((z[2] - z[0]) * (px[1] - px[0]) - (z[1] - z[0]) * (px[2] - px[0])) / area;
    const float slope = static_cast<float>((std::abs(dzdx) + std::abs(dzdy)) * 16777215.0);
    const auto low = [&](const double* v) { return static_cast<int>(std::max(0.0, std::floor(std::min({v[0], v[1], v[2]})) - 1)); };
    const auto high = [&](const double* v) { return static_cast<int>(std::min<double>(out.edge - 1, std::ceil(std::max({v[0], v[1], v[2]})) + 1)); };
    for (int y = low(py); y <= high(py); ++y)
        for (int x = low(px); x <= high(px); ++x)
        {
            const double cx = x + 0.5, cy = y + 0.5;
            double weight[3];
            double nearest = 1e30;
            bool inside = true;
            for (int i = 0; i < 3; ++i)
            {
                const int a = (i + 1) % 3, b = (i + 2) % 3;
                const double e = (px[b] - px[a]) * (cy - py[a]) - (py[b] - py[a]) * (cx - px[a]);
                weight[i] = e / area;
                const double length = std::hypot(px[b] - px[a], py[b] - py[a]);
                const double distance = e / length * (area > 0 ? 1 : -1);
                inside &= distance >= 0;
                nearest = std::min(nearest, distance);
            }
            const size_t at = static_cast<size_t>(y) * out.edge + static_cast<size_t>(x);
            // Within edgePx of an edge the pixel may or may not be covered. The
            // shared diagonal of a quad is covered either way.
            if (nearest < -tolerance.edgePx)
                continue;
            bool boundary = nearest < tolerance.edgePx;
            if (!inside && !boundary)
                continue;
            bool discard = false, threshold = false;
            if (alpha)
            {
                double sum = 0, u = 0, v = 0;
                for (int i = 0; i < 3; ++i)
                {
                    sum += weight[i] * iw[i];
                    u += weight[i] * iw[i] * tri[i].u;
                    v += weight[i] * iw[i] * tri[i].v;
                }
                const float a = bilinearAlpha(*alpha, u / sum, v / sum);
                threshold = std::abs(a - kAlphaRef) < tolerance.alphaBand;
                discard = a < kAlphaRef;
            }
            if (boundary || threshold)
                out.scored[at] = 0;
            if (!inside || discard)
                continue;
            const double depth = weight[0] * z[0] + weight[1] * z[1] + weight[2] * z[2];
            const auto code = static_cast<uint32_t>(std::lround(std::clamp(depth, 0.0, 1.0) * 16777215.0));
            if (code <= out.code[at])
            {
                out.code[at] = code;
                out.slope[at] = slope;
            }
        }
}

// Depth of one volume as the local shadow pass must render it into its layer.
inline ShadowLayer expectedShadow(const Scene& s, uint32_t volume, Control control, const Tolerance& tolerance)
{
    ShadowLayer out;
    out.edge = s.volumes[volume].edge; // the layer keeps its tile
    if (control == Control::SwapSlices && volume < 2)
        volume = 1 - volume;
    const vk_frame::LocalVolume& v = s.volumes[volume];
    out.code.assign(size_t{out.edge} * out.edge, kClearCode);
    out.slope.assign(out.code.size(), 0.f);
    out.scored.assign(out.code.size(), 1);
    const float* m = v.graph.transform;
    const auto project = [&](const float* p, double u, double t) {
        const auto column = [&](int j) { return double{p[0]} * m[j] + double{p[1]} * m[4 + j] + double{p[2]} * m[8 + j] + m[12 + j]; };
        return ClipVertex{column(0), column(1), column(2), column(3), u, t};
    };
    const Texture alpha = alphaTexture();
    const auto triangles = [&](const auto& vertex, const uint16_t* indices, bool cull, const Texture* texture) {
        for (uint32_t i = 0; i < 6; i += 3)
        {
            const ClipVertex tri[3] = {vertex(indices[i]), vertex(indices[i + 1]), vertex(indices[i + 2])};
            raster(out, tri, cull, texture, tolerance);
        }
    };
    for (size_t i = 0; i < s.statics[volume].size(); ++i)
    {
        const vk_frame::LevelDraw& d = s.statics[volume][i];
        if (control == Control::RemoveCaster && volume == 0 && i == 0)
            continue;
        const bool cutout = d.mode == static_cast<uint32_t>(level_shadow::Mode::Cutout);
        if (d.set == 1)
        {
            triangles([&](uint32_t n) { return project(s.vertices1[d.baseVertex + n].position, 0, 0); },
                s.indices1.data() + d.firstIndex, control != Control::SunCull, nullptr);
            continue;
        }
        triangles(
            [&](uint32_t n) {
                const Vertex32& q = s.vertices0[d.baseVertex + n];
                return project(q.position, (q.uv[0] + q.tangent[3] / 255.0) / 1024.0, (q.uv[1] + q.binormal[3] / 255.0) / 1024.0);
            },
            s.indices0.data() + d.firstIndex, cutout || control != Control::SunCull, cutout ? &alpha : nullptr);
    }
    for (size_t i = 0; i < s.models[volume].size(); ++i) // model pipeline: BACK
        triangles([&](uint32_t n) { return project(s.meshVertices[n].position, 0, 0); }, s.meshIndices.data(), true, nullptr);
    return out;
}

// ---- Expected accumulation. A restatement of PSAccum for material 0. ----
struct V3
{
    float x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, V3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 normalize(V3 v) { return v * (1.f / std::max(std::sqrt(dot(v, v)), 1e-6f)); }
inline float saturate(float x) { return std::clamp(x, 0.f, 1.f); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline V3 linearize(V3 c)
{
    const auto f = [](float x) { return std::pow(std::max(x, 0.f), 2.2f); };
    return {f(c.x), f(c.y), f(c.z)};
}
inline float softLight(float base, float blend)
{
    const float dark = base - (1.f - 2.f * blend) * base * (1.f - base);
    const float lite = base + (2.f * blend - 1.f) * (std::sqrt(std::max(base, 0.f)) - base);
    return lerp(lite, dark, blend <= 0.5f ? 1.f : 0.f);
}
// N7DirectShade with material 0: metalness 0, no flora.
inline V3 directShade(V3 N, V3 V, V3 L, const float (&ag)[4], float specularWeight, const float (&raw)[3])
{
    constexpr float pi = 3.14159265f;
    const float lum = ag[0] * 0.2125f + ag[1] * 0.7154f + ag[2] * 0.0721f;
    const float lift = lerp(0.5f, 1.f - lum, 0.1f);
    const V3 boosted{softLight(ag[0], lift), softLight(ag[1], lift), softLight(ag[2], lift)};
    const V3 albedo = linearize(boosted);
    const float gloss = std::sqrt(std::max(ag[3], 0.f));
    const float f0 = saturate(0.01f * std::exp2(-1.f + (gloss * 2.f - 1.f)));
    const float sharp = 0.5f / std::max(0.001f, 1.f - specularWeight);
    float rough = std::pow(std::max(lerp(1.f, 0.5f, ag[3]), 0.f), sharp);
    rough = saturate(rough * rough);
    const float nDotL = saturate(dot(N, L));
    if (nDotL <= 0.f)
        return {};
    const V3 H = normalize(V + L);
    const float nDotH = saturate(dot(N, H)), nDotV = std::max(1e-5f, dot(N, V)), vDotH = saturate(dot(V, H));
    const auto schlick = [](float a, float b, float x) { return lerp(a, b, std::pow(saturate(1.f - x), 5.f)); };
    const float fd90 = 0.5f + 2.f * vDotH * vDotH * rough;
    const V3 diffuse = albedo * (schlick(1.f, fd90, nDotL) * schlick(1.f, fd90, nDotV) / pi);
    const float a = rough * rough, a2 = a * a;
    const float denom = (nDotH * a2 - nDotH) * nDotH + 1.f;
    const float d = a2 / std::max(pi * denom * denom, pi * 1e-12f);
    const float visibility = nDotL * (nDotV * (1.f - a) + a) + nDotV * (nDotL * (1.f - a) + a);
    const float g = visibility > 0.f ? 0.5f / visibility : 0.f;
    const float fresnel = schlick(f0, saturate(50.f * f0), vDotH);
    const float horizon = saturate(dot(N, V) * 2.f);
    const float grey = (saturate(raw[0]) + saturate(raw[1]) + saturate(raw[2])) / 3.f;
    const float spec = d * g * fresnel * horizon * horizon * (1.f - grey * (1.f - kResponse[0]));
    const V3 specular{spec * lerp(1.f, raw[0], kResponse[1]), spec * lerp(1.f, raw[1], kResponse[1]),
        spec * lerp(1.f, raw[2], kResponse[1])};
    return (diffuse + specular) * (nDotL * nDotL * pi);
}

struct LightImage
{
    std::vector<float> rgb;       // 3 per pixel
    std::vector<float> slack;     // 3 per pixel: comparison-filter error bound
    std::vector<uint8_t> scored;  // 0 at a boundary
};
inline LightImage expectedLight(const Scene& s, const std::vector<ShadowLayer>& shadows, Control control,
    const Tolerance& tolerance)
{
    LightImage out;
    out.rgb.assign(size_t{kWidth} * kHeight * 3, 0.f);
    out.slack = out.rgb;
    out.scored.assign(size_t{kWidth} * kHeight, 1);
    if (control == Control::ReversedTriangle) // the target keeps its clear
        return out;
    const float ag[4] = {kAlbedoGloss[0] / 255.f, kAlbedoGloss[1] / 255.f, kAlbedoGloss[2] / 255.f, kAlbedoGloss[3] / 255.f};
    const V3 N{kNormal[0], kNormal[1], kNormal[2]};
    const Texture cookies[2] = {cookieTexture(kCookieA), cookieTexture(kCookieB)};
    const uint32_t firstCookie = s.volumes[0].cookie;
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            const size_t at = size_t{y} * kWidth + x;
            if (!objectId(x))
                continue;
            const float ndcX = (x + 0.5f) / kWidth * 2.f - 1.f;
            const float ndcY = (1.f - (y + 0.5f) / kHeight) * 2.f - 1.f;
            const V3 P{ndcX * kReceiverZ / kProjectionX, ndcY * kReceiverZ / kProjectionY, kReceiverZ};
            const V3 offset = P + N * 0.015f;
            for (uint32_t i = 0; i < kLights; ++i)
            {
                const level_lighting::Light& l = s.lights[i];
                const bool isPoint = l.kind == level_lighting::Kind::Point;
                const V3 position{l.position[0], l.position[1], l.position[2]};
                const V3 direction{l.direction[0], l.direction[1], l.direction[2]};
                const V3 pref = isPoint ? P : offset;
                const V3 V = normalize(pref * -1.f);
                const V3 L2P = pref - position;
                const float rsqrTrue = dot(L2P, L2P);
                const float att = std::pow(saturate(1.f - std::max(rsqrTrue, 0.1f) * l.invRange2), 2.2f);
                if (att <= 0.f)
                    continue;
                const V3 toLight = L2P * (-1.f / std::sqrt(rsqrTrue));
                if (l.kind == level_lighting::Kind::Spot)
                {
                    const float axial = -dot(toLight, direction);
                    if (std::abs(axial - l.cosHalf) < 0.002f)
                        out.scored[at] = 0;
                    if (axial < l.cosHalf)
                        continue;
                }
                else if (l.kind == level_lighting::Kind::OmniFace)
                {
                    // The fixture's face is +z: inside while z is the largest axis.
                    const float side = std::max(std::abs(L2P.x), std::abs(L2P.y));
                    if (std::abs(side - L2P.z) < 0.01f * L2P.z)
                        out.scored[at] = 0;
                    if (side >= L2P.z)
                        continue;
                }
                float visibility = 1.f;
                V3 cookie{1.f, 1.f, 1.f};
                bool cookiePartial = false;
                if (control != Control::NoLocalShadows && l.shadow)
                {
                    const vk_frame::LocalVolume& v = s.volumes[i];
                    if (!v.graph.order.count) // empty row: the light adds nothing
                        continue;
                    const float P4[4] = {offset.x, offset.y, offset.z, 1.f};
                    const auto transform = [&](const float* m, int j) {
                        float sum = 0;
                        for (int k = 0; k < 4; ++k)
                            sum += P4[k] * (control == Control::RowMatrices ? m[j * 4 + k] : m[k * 4 + j]);
                        return sum;
                    };
                    const float sw = transform(v.shadow, 3);
                    if (!(sw > 0.f))
                        continue;
                    const float u = transform(v.shadow, 0) / sw, t = transform(v.shadow, 1) / sw;
                    const float reference = transform(v.shadow, 2) / sw;
                    // Bilinear comparison (LESS_EQUAL) around the tap, clamp addressing.
                    const float tx = u * v.edge + 0.1235962f - 0.5f, ty = t * v.edge + 0.14588318f - 0.5f;
                    const float fx = tx - std::floor(tx), fy = ty - std::floor(ty);
                    const ShadowLayer& layer = shadows[i];
                    float passed[4];
                    for (int k = 0; k < 4; ++k)
                    {
                        const auto clampEdge = [](float c) {
                            return static_cast<uint32_t>(std::clamp(static_cast<int>(std::floor(c)), 0, int{kArrayEdge} - 1));
                        };
                        const uint32_t cx = clampEdge(tx + static_cast<float>(k & 1)), cy = clampEdge(ty + static_cast<float>(k >> 1));
                        uint32_t code = kClearCode;
                        if (cx < layer.edge && cy < layer.edge)
                        {
                            const size_t texel = size_t{cy} * layer.edge + cx;
                            code = layer.code[texel];
                            if (!layer.scored[texel])
                                out.scored[at] = 0;
                        }
                        const double difference = double{reference} * 16777215.0 - code;
                        if (std::abs(difference) < tolerance.compareCodes)
                            out.scored[at] = 0;
                        passed[k] = difference <= 0 ? 1.f : 0.f;
                    }
                    visibility = lerp(lerp(passed[0], passed[1], fx), lerp(passed[2], passed[3], fx), fy);
                    if (l.kind == level_lighting::Kind::Spot)
                    {
                        const float cu = transform(v.lmap, 0) / sw, cv = transform(v.lmap, 1) / sw;
                        uint32_t image = v.cookie;
                        if (control == Control::SwapCookie)
                            image = image == firstCookie ? kCookieB : kCookieA;
                        const Texture& texture = cookies[image];
                        const float column = cu * kTextureEdge - 0.5f;
                        const float f = column - std::floor(column);
                        const auto texel = [&](float c, int channel) {
                            const int cx = std::clamp(static_cast<int>(std::floor(c)), 0, int{kTextureEdge} - 1);
                            const int cy = std::clamp(static_cast<int>(std::floor(cv * kTextureEdge)), 0, int{kTextureEdge} - 1);
                            return texture.texels[(cy * kTextureEdge + cx) * 4 + channel] / 255.f;
                        };
                        // Rows are uniform, so only the horizontal filter matters.
                        cookie = {lerp(texel(column, 0), texel(column + 1, 0), f),
                            lerp(texel(column, 1), texel(column + 1, 1), f),
                            lerp(texel(column, 2), texel(column + 1, 2), f)};
                        cookiePartial = texel(column, 0) != texel(column + 1, 0) || texel(column, 1) != texel(column + 1, 1);
                    }
                }
                const V3 lit = linearize({l.color[0], l.color[1], l.color[2]}) * linearize(cookie) *
                    directShade(N, V, toLight, ag, l.specular, l.color) * att;
                const V3 value = lit * std::pow(visibility, 2.2f);
                out.rgb[at * 3] += value.x;
                out.rgb[at * 3 + 1] += value.y;
                out.rgb[at * 3 + 2] += value.z;
                if (cookiePartial || (visibility > 0.f && visibility < 1.f))
                {
                    const float bound = static_cast<float>(tolerance.filter);
                    out.slack[at * 3] += lit.x * bound;
                    out.slack[at * 3 + 1] += lit.y * bound;
                    out.slack[at * 3 + 2] += lit.z * bound;
                }
            }
        }
    return out;
}

// Pixels of measured (3 floats per pixel) outside the tolerance.
inline uint32_t differing(const LightImage& expected, const float* measured, const Tolerance& tolerance)
{
    uint32_t count = 0;
    for (size_t at = 0; at < expected.scored.size(); ++at)
    {
        if (!expected.scored[at])
            continue;
        for (size_t c = 0; c < 3; ++c)
        {
            const double want = expected.rgb[at * 3 + c];
            const double limit = tolerance.absolute + tolerance.relative * want + expected.slack[at * 3 + c];
            if (!(std::abs(measured[at * 3 + c] - want) <= limit))
            {
                ++count;
                break;
            }
        }
    }
    return count;
}
inline uint32_t differing(const ShadowLayer& expected, const uint32_t* measured, const Tolerance& tolerance)
{
    uint32_t count = 0;
    for (size_t at = 0; at < expected.code.size(); ++at)
        if (expected.scored[at])
            count += std::abs(static_cast<double>(measured[at] & 0xffffffu) - static_cast<double>(expected.code[at])) >
                tolerance.baseCodes + tolerance.gradientPx * expected.slope[at];
    return count;
}
} // namespace local_fixture
