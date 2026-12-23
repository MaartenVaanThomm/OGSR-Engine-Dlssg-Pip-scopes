#pragma once
// Synthetic grass frame and its CPU expectation. The expected values restate
// R4: deffer_grass.vs (align shift, benders), screenspace_wind.h:45-92 (wind),
// deffer_grass.ps (alpha test, Bayer test on the instance alpha, normal and
// depth offset), CULL_NONE for the draw (DetailManager.cpp:406) and a clockwise
// front face (dx10StateUtils.cpp:120). Packing restates level_gbuffer_shader.h.
// Nothing here reads a GPU pass. Standard library and vk_frame.h only, so
// tests/ can check it.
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

namespace grass_fixture
{
constexpr uint32_t kWidth = 256, kHeight = 192;
constexpr size_t kPixels = size_t{kWidth} * kHeight;
constexpr float kProjectionX = 1.f, kProjectionY = 4.f / 3.f, kNear = 0.1f;
constexpr uint32_t kBaseEdge = 8, kFlowEdge = 4;
constexpr uint32_t kFlowImage = 0; // level texture ID
constexpr uint32_t kBatches = 2;
constexpr float kAlphaRef = 0.5f, kGloss = 0.4f;

enum class Control : uint32_t
{
    None,
    BackCull,    // cull BACK: the wrong-wound triangle disappears
    NoWind,      // wind speed zero
    NoBenders,   // bender count zero
    NoAlphaTest, // alphaRef zero
    NoAlign,     // terrain align word zero
    Count
};
inline const char* name(Control c)
{
    static constexpr const char* names[] = {
        "none", "back_cull", "no_wind", "no_benders", "no_alpha_test", "no_align"};
    static_assert(std::size(names) == static_cast<size_t>(Control::Count));
    return names[static_cast<uint32_t>(c)];
}

struct Texture
{
    uint32_t edge = 0;
    std::vector<uint8_t> texels; // RGBA8, one mip
};
// image 0: coloured blade with a transparent hole; image 1: flat red.
inline Texture baseTexture(uint32_t image)
{
    Texture t{kBaseEdge, std::vector<uint8_t>(kBaseEdge * kBaseEdge * 4)};
    for (uint32_t y = 0; y < kBaseEdge; ++y)
        for (uint32_t x = 0; x < kBaseEdge; ++x)
        {
            uint8_t* p = &t.texels[(y * kBaseEdge + x) * 4];
            const bool hole = x >= 3 && x <= 4 && y >= 2 && y <= 3;
            p[0] = static_cast<uint8_t>(image ? 220 : 30 * x);
            p[1] = static_cast<uint8_t>(image ? 40 : 30 * y);
            p[2] = static_cast<uint8_t>(image ? 40 : 100);
            p[3] = static_cast<uint8_t>(!image && hole ? 0 : 255);
        }
    return t;
}
inline Texture flowTexture()
{
    Texture t{kFlowEdge, std::vector<uint8_t>(kFlowEdge * kFlowEdge * 4)};
    for (uint32_t y = 0; y < kFlowEdge; ++y)
        for (uint32_t x = 0; x < kFlowEdge; ++x)
        {
            uint8_t* p = &t.texels[(y * kFlowEdge + x) * 4];
            p[0] = static_cast<uint8_t>(40 + 50 * x);
            p[1] = static_cast<uint8_t>(200 - 40 * y);
            p[2] = static_cast<uint8_t>(60 + 40 * ((x + y) % 4));
            p[3] = 255;
        }
    return t;
}
// Bilinear, wrap addressing, texel centres at (i + 0.5) / edge. weightSteps
// rounds the weights as the sampler's fixed point does (D3D11 and the GPU under
// test: 8 bits); zero keeps them exact.
inline std::array<float, 4> sample(const Texture& t, float u, float v, float weightSteps = 0.f)
{
    const float x = u * static_cast<float>(t.edge) - 0.5f, y = v * static_cast<float>(t.edge) - 0.5f;
    float fx = x - std::floor(x), fy = y - std::floor(y);
    if (weightSteps > 0.f)
    {
        fx = std::round(fx * weightSteps) / weightSteps;
        fy = std::round(fy * weightSteps) / weightSteps;
    }
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const int edge = static_cast<int>(t.edge);
    std::array<float, 4> out{};
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i)
        {
            const int tx = ((x0 + i) % edge + edge) % edge, ty = ((y0 + j) % edge + edge) % edge;
            const float weight = (i ? fx : 1.f - fx) * (j ? fy : 1.f - fy);
            for (int c = 0; c < 4; ++c)
                out[c] += weight * static_cast<float>(t.texels[static_cast<size_t>(ty * edge + tx) * 4 + c]) / 255.f;
        }
    return out;
}

struct Vertex
{
    float position[3], misc[3];
};
static_assert(sizeof(Vertex) == 24);

struct Scene // frame pointers refer into the scene: do not copy
{
    std::vector<Vertex> vertices[kBatches];
    std::vector<uint16_t> indices[kBatches];
    std::vector<float> instances[kBatches]; // 20 floats each
    vk_frame::Mesh meshes[kBatches]{};
    vk_frame::GrassBatch batches[kBatches]{};
    vk_frame::Meadow meadow{};
    vk_frame::Wind wind{};
    float view[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float projection[16]{};
    Scene() = default;
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

inline void addInstance(std::vector<float>& out, float scale, float tx, float ty, float tz, float hemi, float alpha,
    float wave, float gx, float gy, float gz)
{
    const float words[20]{scale, 0, 0, tx, 0, scale, 0, ty, 0, 0, scale, tz, hemi, alpha, wave, 0, gx, gy, gz, 0};
    out.insert(out.end(), words, words + 20);
}

inline void build(Scene& s, Control control = Control::None)
{
    const auto vertex = [](float x, float y, float u, float v) { return Vertex{{x, y, 0.f}, {u, v, 0.f}}; };
    // A quad, clockwise on screen from the camera (+z, y up).
    s.vertices[0] = {vertex(-0.5f, 0, 0, 1), vertex(-0.5f, 1, 0, 0), vertex(0.5f, 1, 1, 0), vertex(0.5f, 0, 1, 1)};
    s.indices[0] = {0, 1, 2, 0, 2, 3};
    // One triangle wound the wrong way. R4 draws it (CULL_NONE).
    s.vertices[1] = {vertex(-0.5f, 0, 0, 1), vertex(-0.5f, 1, 0, 0), vertex(0.5f, 0, 1, 1)};
    s.indices[1] = {0, 2, 1};

    std::vector<float>& a = s.instances[0];
    a.clear();
    addInstance(a, 2.f, -2.6f, -1.5f, 5.f, 0.5f, 1.f, 0.f, 0, 1, 0);              // waves
    addInstance(a, 1.6f, -0.6f, -1.2f, 4.5f, 0.25f, 0.5f, 1.f, 0, 1, 0);          // static, dithered
    addInstance(a, 2.f, -0.1f, -1.6f, 5.5f, 0.75f, 1.f, 1.f, 0.48f, 0.64f, -0.6f); // behind, on a slope
    addInstance(a, 2.f, 2.4f, -1.5f, 5.f, 0.5f, 1.f, 0.f, 0, 1, 0);               // waves, benders
    s.instances[1].clear();
    addInstance(s.instances[1], 1.6f, 0.4f, 0.9f, 5.f, 0.5f, 1.f, 1.f, 0, 1, 0);

    for (uint32_t b = 0; b < kBatches; ++b)
    {
        s.meshes[b] = {b + 1u, s.vertices[b].data(), s.indices[b].data(),
            static_cast<uint32_t>(vk_frame::MeshKind::Grass), sizeof(Vertex),
            static_cast<uint32_t>(s.vertices[b].size()), static_cast<uint32_t>(s.indices[b].size()), 0, 0};
        s.batches[b] = {s.instances[b].data(), static_cast<uint32_t>(s.instances[b].size() / 20), b, b, b};
    }

    s.meadow = {};
    s.meadow.grass = s.batches;
    s.meadow.grassCount = kBatches;
    s.meadow.alphaRef = control == Control::NoAlphaTest ? 0.f : kAlphaRef;
    s.meadow.gloss = kGloss;
    s.meadow.align = control == Control::NoAlign ? 0.f : 1.f;
    const float params[4]{9.5f, 1.4f, 1.5f, 0.4f}; // ssfx_wind_grass default (xrRender_console.cpp:312)
    std::memcpy(s.meadow.params, params, sizeof(params));
    const float setup[4]{1.5f, 0.8f, 0.6f, control == Control::NoBenders ? 0.f : 2.f};
    std::memcpy(s.meadow.setup, setup, sizeof(setup));
    // Bender 0: dynamic, no direction limit. Bender 1: radius 0, so it uses the
    // setup radius and scales, with a direction limit.
    const float positions[2][4]{{1.9f, -0.5f, 4.6f, 2.f}, {-3.2f, -0.9f, 4.8f, 0.f}};
    const float facing[2][4]{{0.f, -99.f, 0.f, 0.5f}, {0.6f, 0.8f, 0.f, 0.7f}};
    for (int i = 0; i < 2; ++i)
    {
        std::memcpy(s.meadow.benders[i], positions[i], 16);
        std::memcpy(s.meadow.benders[i + 16], facing[i], 16);
    }

    s.wind = {};
    s.wind.image = kFlowImage;
    s.wind.direction = 0.8f;
    s.wind.velocity = control == Control::NoWind ? 0.f : 500.f;
    s.wind.anim[0] = 0.7f;
    s.wind.anim[1] = 1.3f;
    s.wind.setup[3] = control == Control::NoWind ? 0.f : 0.1f; // trees minimum speed

    std::fill(std::begin(s.projection), std::end(s.projection), 0.f);
    s.projection[0] = kProjectionX;
    s.projection[5] = kProjectionY;
    s.projection[10] = 1.f;
    s.projection[11] = 1.f;
    s.projection[14] = -kNear;
}

struct Tolerance
{
    double edgePx = 0, alphaBand = 0, albedoCodes = 0, normal = 0, depth = 0, ndc = 0, maxUnscored = 0;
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
    if (values.size() != 8)
        return false;
    out = {values["edge_px"], values["alpha_band"], values["albedo_codes"], values["normal_absolute"],
        values["depth_absolute"], values["ndc_absolute"], values["max_unscored_fraction"],
        static_cast<uint32_t>(values["min_control_pixels"])};
    return out.edgePx > 0 && out.albedoCodes > 0 && out.maxUnscored > 0 && out.minControlPixels > 0;
}

// The float-to-half bits of a normal value, dropping mantissa bits past ten.
inline uint16_t exactHalf(float value)
{
    uint32_t bits;
    std::memcpy(&bits, &value, 4);
    return static_cast<uint16_t>(
        ((bits >> 16) & 0x8000u) | ((((bits >> 23) & 0xffu) - 112u) << 10) | ((bits >> 13) & 0x3ffu));
}
// level_gbuffer PackSurface as the half the RGBA16F plane stores (exact: the
// code sits in the bits a half keeps).
inline uint16_t surfaceHalf(float hemi, float material)
{
    const uint32_t hc = static_cast<uint32_t>(std::clamp(hemi, 0.f, 1.f) * 255.9f);
    const uint32_t mc = static_cast<uint32_t>(static_cast<int>(material / 1.333333333f * 31.f)) & 31u;
    uint32_t packed = 0x40000000u | (hc << 13) | (mc << 21);
    if (!(packed & 0x02000000u))
        packed |= 0x04000000u;
    if (mc & 16u)
        packed |= 0x80000000u;
    float word;
    std::memcpy(&word, &packed, 4);
    return exactHalf(word);
}

struct Float3
{
    float x, y, z;
};

// deffer_grass.vs main with SSFX_WIND and SSFX_INTER_GRASS, one vertex.
inline Float3 worldPosition(const Scene& s, const Texture& flow, const Vertex& v, const float* i)
{
    Float3 p{i[0] * v.position[0] + i[1] * v.position[1] + i[2] * v.position[2] + i[3],
        i[4] * v.position[0] + i[5] * v.position[1] + i[6] * v.position[2] + i[7],
        i[8] * v.position[0] + i[9] * v.position[1] + i[10] * v.position[2] + i[11]};
    const float height = p.y - i[7];
    p.x -= 0.5f * i[16] * height * s.meadow.align;
    p.z -= 0.5f * i[18] * height * s.meadow.align;
    if (i[14] != 0.f)
        return p; // no waving, no benders

    // screenspace_wind.h: ssfx_wind_setup and ssfx_wind_grass
    const float radians = -s.wind.direction + 1.57079f;
    const float speed = std::max(s.wind.setup[3], std::clamp(s.wind.velocity * 0.001f, 0.f, 1.f));
    const float limit = std::clamp(height * height - 0.01f, 0.f, 1.f) * std::clamp(1.f - height * 0.1f, 0.f, 1.f);
    const float* g = s.meadow.params; // anim speed, turbulence, push, wave
    const std::array<float, 4> f =
        sample(flow, (p.x - s.wind.anim[0] * g[0]) * 0.018f, (p.z - s.wind.anim[1] * g[0]) * 0.018f, 256.f);
    const float swayX = (f[0] * 2.f - 1.f) * g[1], swayZ = (f[1] * 2.f - 1.f) * g[1];
    p.x += (swayX + f[2] * std::cos(radians) * g[2]) * speed * limit;
    p.y += f[2] * g[3] * speed * limit;
    p.z += (swayZ + f[2] * std::sin(radians) * g[2]) * speed * limit;

    for (int b = 0; b < static_cast<int>(s.meadow.setup[3]); ++b)
    {
        const float* at = s.meadow.benders[b];
        const float* dir = s.meadow.benders[b + 16];
        const bool fixed = at[3] <= 0.f;
        float heightLimit = 1.f - std::clamp(std::abs(p.y - at[1]) / (fixed ? 2.f : at[3]), 0.f, 1.f);
        heightLimit *= height;
        const float radius = fixed ? s.meadow.setup[0] : at[3];
        const float strengthH = dir[3] * (fixed ? s.meadow.setup[1] : 1.f);
        const float strengthV = dir[3] * (fixed ? s.meadow.setup[2] : 1.f);
        const float dist = std::hypot(p.x - at[0], p.z - at[2]);
        const float bend = 1.f - std::clamp(dist / (radius + 0.001f), 0.f, 1.f);
        const Float3 delta{p.x - at[0], p.y - at[1], p.z - at[2]};
        const float scale = bend / std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
        Float3 shove{delta.x * scale, delta.y * scale, delta.z * scale};
        const float gate = dir[1] >= -1.f
            ? std::clamp((shove.x * dir[0] + shove.y * dir[1] + shove.z * dir[2]) * 5.f, 0.f, 1.f)
            : 1.f;
        shove.x *= gate;
        shove.z *= gate;
        p.x += shove.x * 2.f * strengthH * heightLimit;
        p.z += shove.z * 2.f * strengthH * heightLimit;
        p.y -= bend * 0.6f * strengthV * heightLimit * gate;
    }
    return p;
}

struct Image
{
    std::vector<uint32_t> id;
    std::vector<uint8_t> albedo;   // RGBA8
    std::vector<uint16_t> surface; // the half in position.w
    std::vector<float> position;   // oct x, oct y, view depth
    std::vector<float> depth;      // the depth buffer
    std::vector<uint8_t> scored;
    size_t covered = 0, unscored = 0;
    Image()
        : id(kPixels), albedo(kPixels * 4), surface(kPixels), position(kPixels * 3), depth(kPixels, 1.f),
          scored(kPixels, 1)
    {
    }
};

inline Image expected(const Scene& s, const Tolerance& tolerance, bool cullBack)
{
    Image out;
    const Texture flow = flowTexture();
    const Texture bases[kBatches]{baseTexture(0), baseTexture(1)};
    static constexpr float kBayer[16] = {1, 9, 3, 11, 13, 5, 15, 7, 4, 12, 2, 10, 16, 8, 14, 6};
    for (uint32_t b = 0; b < s.meadow.grassCount; ++b)
    {
        const vk_frame::GrassBatch& batch = s.meadow.grass[b];
        for (uint32_t instance = 0; instance < batch.count; ++instance)
        {
            const float* words = batch.instances + size_t{instance} * 20;
            // view is identity, so the view normal is the ground normal
            const float inv = 1.f / std::sqrt(words[16] * words[16] + words[17] * words[17] + words[18] * words[18]);
            const float n[3]{words[16] * inv, words[17] * inv, words[18] * inv};
            const float l1 = std::abs(n[0]) + std::abs(n[1]) + std::abs(n[2]);
            float ox = n[0] / l1, oy = n[1] / l1;
            if (n[2] < 0.f)
            {
                const float x = ox, y = oy;
                ox = (1.f - std::abs(y)) * (x >= 0.f ? 1.f : -1.f);
                oy = (1.f - std::abs(x)) * (y >= 0.f ? 1.f : -1.f);
            }
            for (size_t first = 0; first + 3 <= s.indices[batch.mesh].size(); first += 3)
            {
                float sx[3], sy[3], invW[3], z[3], viewZ[3], u[3], v[3];
                for (int k = 0; k < 3; ++k)
                {
                    const Vertex& vertex = s.vertices[batch.mesh][s.indices[batch.mesh][first + k]];
                    const Float3 p = worldPosition(s, flow, vertex, words);
                    invW[k] = 1.f / p.z;
                    sx[k] = (p.x * kProjectionX * invW[k] * 0.5f + 0.5f) * kWidth;
                    sy[k] = (0.5f - p.y * kProjectionY * invW[k] * 0.5f) * kHeight;
                    z[k] = (p.z - kNear) * invW[k];
                    viewZ[k] = p.z;
                    u[k] = vertex.misc[0];
                    v[k] = vertex.misc[1];
                }
                // Positive: clockwise on screen (y down), R4's front face.
                const float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sy[1] - sy[0]) * (sx[2] - sx[0]);
                if (area == 0.f || (cullBack && area < 0.f))
                    continue;
                for (uint32_t py = 0; py < kHeight; ++py)
                    for (uint32_t px = 0; px < kWidth; ++px)
                    {
                        const float cx = static_cast<float>(px) + 0.5f, cy = static_cast<float>(py) + 0.5f;
                        const size_t at = size_t{py} * kWidth + px;
                        float weight[3];
                        bool inside = true;
                        for (int k = 0; k < 3; ++k)
                        {
                            const int a = (k + 1) % 3, c = (k + 2) % 3;
                            const float ex = sx[c] - sx[a], ey = sy[c] - sy[a];
                            weight[k] = (ex * (cy - sy[a]) - ey * (cx - sx[a])) / area;
                            inside &= weight[k] >= 0.f;
                            const float t = std::clamp(
                                ((cx - sx[a]) * ex + (cy - sy[a]) * ey) / (ex * ex + ey * ey), 0.f, 1.f);
                            if (std::hypot(cx - sx[a] - t * ex, cy - sy[a] - t * ey) < tolerance.edgePx)
                                out.scored[at] = 0;
                        }
                        if (!inside)
                            continue;
                        float persp[3], sum = 0.f, ndc = 0.f;
                        for (int k = 0; k < 3; ++k)
                        {
                            persp[k] = weight[k] * invW[k];
                            sum += persp[k];
                            ndc += weight[k] * z[k];
                        }
                        float tu = 0.f, tv = 0.f, depth = 0.f;
                        for (int k = 0; k < 3; ++k)
                        {
                            tu += persp[k] / sum * u[k];
                            tv += persp[k] / sum * v[k];
                            depth += persp[k] / sum * viewZ[k];
                        }
                        const std::array<float, 4> albedo = sample(bases[batch.image], tu, tv);
                        if (s.meadow.alphaRef > 0.f && std::abs(albedo[3] - s.meadow.alphaRef) < tolerance.alphaBand)
                            out.scored[at] = 0;
                        if (albedo[3] < s.meadow.alphaRef)
                            continue;
                        if (words[13] < kBayer[(px % 4) * 4 + py % 4] / 17.f)
                            continue;
                        if (ndc > out.depth[at])
                            continue;
                        out.depth[at] = ndc;
                        out.id[at] = 0x40000000u | b;
                        for (int c = 0; c < 3; ++c)
                            out.albedo[at * 4 + c] = static_cast<uint8_t>(std::lround(albedo[c] * 255.f));
                        out.albedo[at * 4 + 3] = static_cast<uint8_t>(std::lround(s.meadow.gloss * 255.f));
                        out.position[at * 3] = ox * 0.5f + 0.5f;
                        out.position[at * 3 + 1] = oy * 0.5f + 0.5f;
                        out.position[at * 3 + 2] = depth + n[2] * 0.025f;
                        out.surface[at] = surfaceHalf(words[12], 0.15f); // MAT_FLORA
                    }
            }
        }
    }
    for (size_t at = 0; at < kPixels; ++at)
    {
        out.covered += out.id[at] != 0;
        out.unscored += !out.scored[at];
    }
    return out;
}

inline float halfToFloat(uint16_t h)
{
    const int exponent = (h >> 10) & 31, mantissa = h & 1023;
    const float value = exponent == 0 ? std::ldexp(static_cast<float>(mantissa), -24)
        : exponent == 31              ? INFINITY
                                      : std::ldexp(static_cast<float>(mantissa + 1024), exponent - 25);
    return h >> 15 ? -value : value;
}

// The four planes as read back: R32_UINT, RGBA8, RGBA16F halves, D32.
struct Planes
{
    std::vector<uint32_t> id;
    std::vector<uint8_t> albedo;
    std::vector<uint16_t> position;
    std::vector<float> depth;
};

// Pixels, among those the reference scores, where any plane is out of tolerance.
inline uint32_t differing(const Image& want, const Planes& got, const Tolerance& t)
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
            bad |= !(std::abs(halfToFloat(got.position[at * 4 + c]) - want.position[at * 3 + c]) <= t.normal);
        bad |= !(std::abs(halfToFloat(got.position[at * 4 + 2]) - want.position[at * 3 + 2]) <= t.depth);
        bad |= got.position[at * 4 + 3] != want.surface[at];
        bad |= !(std::abs(got.depth[at] - want.depth[at]) <= t.ndc);
        wrong += bad;
    }
    return wrong;
}

inline Planes planesOf(const Image& image)
{
    Planes out{image.id, image.albedo, std::vector<uint16_t>(kPixels * 4), image.depth};
    for (size_t at = 0; at < kPixels; ++at)
    {
        for (int c = 0; c < 3; ++c)
        {
            const float value = image.position[at * 3 + c];
            out.position[at * 4 + c] = value == 0.f ? uint16_t{0} : exactHalf(value);
        }
        out.position[at * 4 + 3] = image.surface[at];
    }
    return out;
}
}
