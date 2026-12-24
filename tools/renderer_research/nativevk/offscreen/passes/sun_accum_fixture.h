#pragma once
// The sun on top of the local-light scene of local_fixture.h: three synthetic
// cascade maps, their receiver matrices and the CPU expectation of the combined
// accumulation. The expected values restate the sun branch of PSAccum
// (level_deferred_shader.h); nothing here reads a GPU pass. Scored with
// local_lights_tolerance.txt.
// The camera depth holds a nearer surface than the G-buffer (kCameraZ), so the
// cascade selection is seen to use it while shading uses the G-buffer.
// Standard library, vk_frame.h and level_local.h only, so tests/ can check it.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "local_fixture.h"

namespace sun_accum_fixture
{
using local_fixture::V3;

constexpr uint32_t kEdge[3] = {256, 256, 128};
constexpr uint32_t kCells[3][2] = {{8, 8}, {12, 6}, {16, 16}}; // checker per map
constexpr uint32_t kLitCode = 0xffffffu, kShadowCode = 0x400000u;
constexpr float kReference = 0.5f; // receiver depth in every cascade
constexpr float kCameraZ = 4.f;
constexpr float kClipHalf[3][2] = {{1.2f, 2.f}, {2.6f, 4.f}, {6.f, 6.f}};  // selection volumes
constexpr float kShadowHalf[3][2] = {{2.03f, 2.57f}, {4.07f, 4.53f}, {5.23f, 4.03f}}; // map coverage
constexpr float kSunColor[4] = {0.9f, 0.8f, 0.6f, 0.4f};
constexpr float kSunDirection[4] = {0.3f, -0.4f, 0.866f, 0.f}; // the way it travels
constexpr float kUnscaledSun[4] = {0.9f, 0.8f, 0.6f, 0.f};
inline float cameraRawDepth() { return 1.f - 0.1f / kCameraZ; } // the fixture projection

enum class Fault : uint32_t
{
    None,
    WrongCascade,  // the near and middle selection volumes swapped
    NoSunShadow,   // the receiver left inactive
    SwappedMaps,   // the sun maps in the local array, the local layers in the cascades
    GBufferDepth,  // camera depth ignored: selection at the shading depth
    OutsideLit,    // expectation only: a Load off the map taken as lit
    Count
};
inline const char* name(Fault f)
{
    static constexpr const char* names[] = {"none", "wrong_cascade", "no_sun_shadow", "swapped_maps",
        "gbuffer_depth", "outside_lit"};
    static_assert(std::size(names) == static_cast<size_t>(Fault::Count));
    return names[static_cast<uint32_t>(f)];
}

// The far map's left and right borders hold single shadowed texels at odd
// coordinates. The blocker search steps by two, so about three pixels in four
// find none of them in the map: whether a Load off the map is a blocker then
// decides whether the filter runs.
constexpr uint32_t kBorder = 8;

inline std::vector<uint32_t> map(uint32_t cascade)
{
    const uint32_t edge = kEdge[cascade];
    std::vector<uint32_t> codes(size_t{edge} * edge);
    for (uint32_t y = 0; y < edge; ++y)
        for (uint32_t x = 0; x < edge; ++x)
        {
            const bool border = cascade == 2 && (x < kBorder || x >= edge - kBorder);
            const bool shadowed = border
                ? (x & y & 1u) != 0
                : ((x * kCells[cascade][0] / edge + y * kCells[cascade][1] / edge + cascade) & 1u) != 0;
            codes[size_t{y} * edge + x] = shadowed ? kShadowCode : kLitCode;
        }
    return codes;
}

// Fills the matrices and quality; the caster graphs stay empty.
inline vk_frame::SunShadows receiver(uint32_t quality)
{
    vk_frame::SunShadows sun{};
    for (uint32_t c = 0; c < 3; ++c)
    {
        float* v = sun.volume[c];
        v[0] = 1.f / kClipHalf[c][0];
        v[5] = 1.f / kClipHalf[c][1];
        v[14] = 0.8f;
        v[15] = 1.f;
        float* s = sun.shadow[c];
        s[0] = 0.5f / kShadowHalf[c][0];
        s[5] = -0.5f / kShadowHalf[c][1];
        s[12] = s[13] = 0.5f;
        s[14] = kReference;
        s[15] = 1.f;
    }
    sun.nearEdge = kEdge[0];
    sun.farEdge = kEdge[2];
    sun.quality = quality;
    return sun;
}

// shadow.h disk and quality schedule, as N7SunFilter samples them.
constexpr float kDisk[32][2] = {{0.0617981f, 0.07294159f}, {0.6470215f, 0.7474022f}, {-0.5987766f, -0.7512833f},
    {-0.693034f, 0.6913887f}, {0.6987045f, -0.6843052f}, {-0.9402866f, 0.04474335f}, {0.8934509f, 0.07369385f},
    {0.1592735f, -0.9686295f}, {-0.05664673f, 0.995282f}, {-0.1203411f, -0.1301079f}, {0.1741608f, -0.1682285f},
    {-0.09369049f, 0.3196758f}, {0.185363f, 0.3213367f}, {-0.1493771f, -0.3147511f}, {0.4452095f, 0.2580113f},
    {-0.1080467f, -0.5329178f}, {0.1604507f, 0.5460774f}, {-0.4037193f, -0.2611179f}, {0.5947998f, -0.2146744f},
    {0.3276062f, 0.9244621f}, {-0.6518704f, -0.2503952f}, {-0.3580975f, 0.2806469f}, {0.8587891f, 0.4838005f},
    {-0.1596546f, -0.8791054f}, {-0.3096867f, 0.5588146f}, {-0.5128918f, 0.1448544f}, {0.8581337f, -0.424046f},
    {0.1562584f, -0.5610626f}, {-0.7647934f, 0.2709858f}, {-0.3090832f, 0.9020988f}, {0.3935608f, 0.4609676f},
    {0.3929337f, -0.5010948f}};
constexpr uint32_t kSamples[5] = {1, 8, 12, 20, 32};

// Bilinear LESS_OR_EQUAL comparison, clamp to edge.
inline double compare(const std::vector<uint32_t>& codes, uint32_t edge, double u, double v)
{
    const double x = u * edge - 0.5, y = v * edge - 0.5, fx = x - std::floor(x), fy = y - std::floor(y);
    const auto at = [&](double px, double py) {
        const auto clamp = [&](double c) {
            return static_cast<size_t>(std::clamp(static_cast<int>(std::floor(c)), 0, static_cast<int>(edge) - 1));
        };
        return kReference <= codes[clamp(py) * edge + clamp(px)] / 16777215.0 ? 1.0 : 0.0;
    };
    return (at(x, y) * (1 - fx) + at(x + 1, y) * fx) * (1 - fy) + (at(x, y + 1) * (1 - fx) + at(x + 1, y + 1) * fx) * fy;
}

// N7SunFilter. A Load off the map returns 0, as in D3D (robustImageAccess in
// Vulkan), and counts as a blocker. scored is cleared where the truncated centre
// of the blocker search is within rounding of the next texel.
inline double filter(const std::vector<uint32_t>& codes, uint32_t edge, double u, double v, uint32_t quality,
    bool& scored, bool outsideLit = false)
{
    const uint32_t samples = kSamples[quality];
    if (samples == 1)
        return compare(codes, edge, u + 0.1235962 / edge, v + 0.14588318 / edge);
    double radius = 2.0;
    if (samples == 32)
    {
        const double px = u * edge, py = v * edge;
        const int cx = static_cast<int>(px), cy = static_cast<int>(py);
        if (std::abs(px - std::round(px)) < 0.002 || std::abs(py - std::round(py)) < 0.002)
        {
            scored = false;
            return 1.0;
        }
        double sum = 0;
        uint32_t count = 0;
        for (int y = -4; y <= 4; y += 2)
            for (int x = -4; x <= 4; x += 2)
            {
                const int tx = cx + x, ty = cy + y;
                const bool inside = tx >= 0 && ty >= 0 && tx < static_cast<int>(edge) && ty < static_cast<int>(edge);
                const double depth = inside ? codes[static_cast<size_t>(ty) * edge + static_cast<size_t>(tx)] / 16777215.0
                    : outsideLit ? 1.0 : 0.0;
                if (depth < kReference - 0.0001)
                {
                    sum += depth;
                    ++count;
                }
            }
        if (!count)
            return 1.0;
        const double blocker = sum / count;
        const double width = std::clamp((kReference - blocker) * 150.0 / std::max(blocker, 1e-8), 0.0, 1.0);
        radius = std::max(1.0, 4.0 * width * width);
    }
    double visibility = 0;
    for (uint32_t tap = 0; tap < samples; ++tap)
        visibility += compare(codes, edge, u + kDisk[tap][0] * radius / edge, v + kDisk[tap][1] * radius / edge);
    return visibility / samples;
}

// local is the expected image of the local lights; the sun is added to it.
inline local_fixture::LightImage expected(local_fixture::LightImage out, uint32_t quality, Fault fault,
    const local_fixture::Tolerance& tolerance)
{
    using namespace local_fixture;
    const vk_frame::SunShadows sun = receiver(quality);
    const std::vector<uint32_t> maps[3] = {map(0), map(1), map(2)};
    const float ag[4] = {kAlbedoGloss[0] / 255.f, kAlbedoGloss[1] / 255.f, kAlbedoGloss[2] / 255.f, kAlbedoGloss[3] / 255.f};
    const V3 N{kNormal[0], kNormal[1], kNormal[2]};
    const V3 toSun = normalize(V3{-kSunDirection[0], -kSunDirection[1], -kSunDirection[2]});
    const float raw[3] = {kSunColor[0], kSunColor[1], kSunColor[2]};
    const V3 color = linearize({kSunColor[0], kSunColor[1], kSunColor[2]});
    const float selectZ = fault == Fault::GBufferDepth ? kReceiverZ : kCameraZ;
    for (uint32_t y = 0; y < kHeight; ++y)
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            const size_t at = size_t{y} * kWidth + x;
            if (!objectId(x))
                continue;
            const float ndcX = (x + 0.5f) / kWidth * 2.f - 1.f;
            const float ndcY = (1.f - (y + 0.5f) / kHeight) * 2.f - 1.f;
            const V3 P{ndcX * kReceiverZ / kProjectionX, ndcY * kReceiverZ / kProjectionY, kReceiverZ};
            const V3 Ps = P + N * 0.015f;
            double visibility = 1.0;
            bool scored = true;
            if (fault != Fault::NoSunShadow)
            {
                const float cx = std::abs(ndcX * selectZ / kProjectionX), cy = std::abs(ndcY * selectZ / kProjectionY);
                uint32_t cascade = 2;
                for (uint32_t c = 0; c < 2; ++c)
                {
                    const uint32_t volume = fault == Fault::WrongCascade ? 1 - c : c;
                    const float rx = cx / kClipHalf[volume][0], ry = cy / kClipHalf[volume][1];
                    scored &= std::abs(rx - 1.f) > 0.003f && std::abs(ry - 1.f) > 0.003f;
                    if (rx <= 1.f && ry <= 1.f)
                    {
                        cascade = c;
                        break;
                    }
                }
                const float* m = sun.shadow[cascade];
                const double u = double{Ps.x} * m[0] + m[12], v = double{Ps.y} * m[5] + m[13];
                visibility = filter(maps[cascade], kEdge[cascade], u, v, quality, scored, fault == Fault::OutsideLit);
                if (cascade == 2)
                {
                    double fade = 1;
                    for (const double side : {u, 1 - u, v, 1 - v})
                    {
                        const double t = std::clamp(side / 0.1, 0.0, 1.0);
                        fade *= t * t * (3 - 2 * t);
                    }
                    visibility = 1 + (visibility - 1) * fade;
                }
            }
            const V3 V = normalize(Ps * -1.f);
            const V3 full = color * directShade(N, V, toSun, ag, kSunColor[3], raw);
            const float shade = std::pow(static_cast<float>(visibility), 2.2f);
            const float term[3] = {full.x * shade, full.y * shade, full.z * shade};
            const float whole[3] = {full.x, full.y, full.z};
            const bool partial = visibility > 0 && visibility < 1;
            for (size_t c = 0; c < 3; ++c)
            {
                out.rgb[at * 3 + c] += term[c];
                if (partial)
                    out.slack[at * 3 + c] += static_cast<float>(tolerance.filter) * whole[c];
            }
            if (!scored)
                out.scored[at] = 0;
        }
    return out;
}
}
