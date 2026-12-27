#pragma once
// Synthetic wallmarks over a prefilled albedo, depth and object id, and their
// CPU expectation. Restates R4: shared/wmark.h (wmark_shift), wmark.vs and
// common_functions.h:74-77 (uv), simple.ps (one sample),
// effects_wallmarkblend.s (src alpha / inverse src alpha, depth test without
// write, colour mask RGB), phase_wallmarks (CULL_CCW: back faces culled; stencil
// >= 1, here object id != 0; r4_rendertarget_phase_combine.cpp:661-668).
// R4 loads the packed normal as R8G8B8A8_UNORM unswizzled (dx10BufferUtils.cpp:54)
// and wmark.vs uses it as is, so x and z are swapped in the offset. The pinned
// module reads .bgr; it is a planted fault here. The marks face the camera with
// true normal (0, 0, -1), so R4 moves them along -x and the pinned module 7 mm
// towards the eye, and the fourth mark's depth rectangle separates the two.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "raster_fixture.h"

#include <cstring>

#include "../../../../../ogsr_engine/Include/vk_frame.h"

namespace wallmark_fixture
{
using namespace raster_fixture;

constexpr uint32_t kImages = 2, kTextureEdge = 8, kMarks = 4;
constexpr uint8_t kAlbedo[4]{100, 120, 140, 77};
constexpr float kReceiverZ = 5.f, kOccluderZ = 3.f;
// Prefill over the albedo, depth at kReceiverZ and id 7.
constexpr Rect kOccluder{70, 60, 30, 70}; // depth nearer than the marks
constexpr Rect kBackground{130, 80, 40, 60}; // object id 0
// Over the left half of the fourth mark: depth between R4's and the pinned
// module's position of its centre.
constexpr Rect kSplit{100, 14, 28, 24};
constexpr float kSplitCentre[3]{0.f, 2.8f, kReceiverZ};
// Packed D3DCOLOR bytes (z, y, x) of the true normal (0, 0, -1).
constexpr uint8_t kNormal[4]{0, 128, 128, 0};

enum class Control : uint32_t
{
    None,
    CullNone,     // the wrong-wound mark appears
    NoOccluder,   // the near depth rectangle is missing
    NoBackground, // every pixel has an object id
    SwapOrder,    // the two overlapping marks in the other order
    PinnedNormal, // the pinned .bgr vertex shader
    Count
};
inline const char* name(Control c)
{
    static constexpr const char* names[] = {"none", "cull_none", "no_occluder", "no_background", "swap_order", "pinned_normal"};
    static_assert(std::size(names) == static_cast<size_t>(Control::Count));
    return names[static_cast<uint32_t>(c)];
}

inline Texture texture(uint32_t image)
{
    Texture t{kTextureEdge, std::vector<uint8_t>(kTextureEdge * kTextureEdge * 4)};
    for (uint32_t y = 0; y < kTextureEdge; ++y)
        for (uint32_t x = 0; x < kTextureEdge; ++x)
        {
            uint8_t* p = &t.texels[(y * kTextureEdge + x) * 4];
            p[0] = static_cast<uint8_t>(image ? 220 : 30 * x);
            p[1] = static_cast<uint8_t>(image ? 30 : 30 * y);
            p[2] = static_cast<uint8_t>(image ? 40 : 200);
            p[3] = static_cast<uint8_t>(image ? 128 : 40 + 30 * x);
        }
    return t;
}

struct Vertex // the 32-byte static layout
{
    float position[3];
    uint8_t normal[4], tangent[4], binormal[4];
    int16_t uv[4]; // at byte 24; uvOffset 28 reads the second pair
};
static_assert(sizeof(Vertex) == 32);

struct Scene // frame pointers refer into the scene: do not copy
{
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
    vk_game::VertexSource vertexSource{};
    vk_game::IndexSource indexSource{};
    vk_frame::LevelBuffers level{};
    std::vector<vk_frame::LevelDraw> draws;
    vk_frame::Wallmarks marks{};
    Scene() = default;
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
};

inline void build(Scene& s, Control control = Control::None)
{
    s.vertices.clear();
    s.indices.clear();
    s.draws.clear();
    // A quad on the receiver plane, clockwise on screen unless reversed.
    const auto quad = [&](float x0, float y0, float x1, float y1, uint32_t uvOffset, uint32_t image, bool reversed) {
        const uint32_t base = static_cast<uint32_t>(s.vertices.size());
        const float corner[4][4]{{x0, y0, 0, 1}, {x0, y1, 0, 0}, {x1, y1, 1, 0}, {x1, y0, 1, 1}};
        for (const float(&c)[4] : corner)
        {
            Vertex v{{c[0], c[1], kReceiverZ}, {}, {128, 128, 128, 51}, {128, 128, 128, 102}, {}};
            std::memcpy(v.normal, kNormal, sizeof(v.normal));
            const int slot = uvOffset == 24u ? 0 : 2;
            v.uv[slot] = static_cast<int16_t>(c[2] * 1024);
            v.uv[slot + 1] = static_cast<int16_t>(c[3] * 1024);
            s.vertices.push_back(v);
        }
        const uint32_t first = static_cast<uint32_t>(s.indices.size());
        const uint16_t cw[6]{0, 1, 2, 0, 2, 3}, ccw[6]{0, 2, 1, 0, 3, 2};
        s.indices.insert(s.indices.end(), reversed ? ccw : cw, (reversed ? ccw : cw) + 6);
        vk_frame::LevelDraw d{};
        d.ordinal = static_cast<uint32_t>(s.draws.size());
        d.stride = 32;
        d.baseVertex = base;
        d.vertexCount = 4;
        d.firstIndex = first;
        d.indexCount = 6;
        d.lod = -1;
        d.uvOffset = uvOffset;
        d.image = image;
        d.mode = 1; // alpha blend
        s.draws.push_back(d);
    };
    quad(-3.6f, -2.2f, 0.6f, 1.6f, 24, 0, false);
    quad(-0.9f, -1.4f, 2.4f, 2.2f, 28, 1, false);
    quad(2.8f, -2.6f, 4.4f, -0.4f, 24, 1, true); // wrong winding: not drawn
    quad(-1.f, 2.6f, 1.f, 3.f, 24, 1, false);    // across the split depth
    if (control == Control::SwapOrder)
    {
        std::swap(s.draws[0], s.draws[1]);
        std::swap(s.draws[0].ordinal, s.draws[1].ordinal);
    }

    s.vertexSource = {reinterpret_cast<const uint8_t*>(s.vertices.data()), static_cast<uint32_t>(s.vertices.size()), 32};
    s.indexSource = {s.indices.data(), static_cast<uint32_t>(s.indices.size())};
    s.level = {};
    s.level.bytes = sizeof(s.level);
    s.level.worldGeneration = 1;
    s.level.sets[0] = {&s.vertexSource, &s.indexSource, 1, 1};

    s.marks = {};
    s.marks.draws = s.draws.data();
    s.marks.count = static_cast<uint32_t>(s.draws.size());
    s.marks.direction[2] = 1.f;
    projection(s.marks.viewProjection);
}

struct Tolerance
{
    double edgePx = 0, albedoCodes = 0, maxUnscored = 0, minControlPixels = 0;
};
inline bool load(const std::string& path, Tolerance& out)
{
    return raster_fixture::load(path, {{"edge_px", &out.edgePx}, {"albedo_codes", &out.albedoCodes},
        {"max_unscored_fraction", &out.maxUnscored}, {"min_control_pixels", &out.minControlPixels}});
}

// shared/wmark.h, with eye_position and eye_direction from the stream.
inline Point shifted(const vk_frame::Wallmarks& w, const Vertex& v, uint32_t uvOffset, bool pinnedNormal = false)
{
    float p[3]{v.position[0], v.position[1], v.position[2]};
    const float d = std::sqrt((w.eye[0] - p[0]) * (w.eye[0] - p[0]) + (w.eye[1] - p[1]) * (w.eye[1] - p[1]) +
        (w.eye[2] - p[2]) * (w.eye[2] - p[2]));
    const float s = 0.003f + (0.011f - 0.003f) * d;
    for (int i = 0; i < 3; ++i)
        p[i] += (2.f * static_cast<float>(v.normal[pinnedNormal ? 2 - i : i]) / 255.f - 1.f) * 0.007f;
    float view[3], length = 0.f;
    for (int i = 0; i < 3; ++i)
        view[i] = p[i] - w.eye[i], length += view[i] * view[i];
    float sum[3], sumLength = 0.f;
    for (int i = 0; i < 3; ++i)
        sum[i] = w.direction[i] + view[i] / std::sqrt(length), sumLength += sum[i] * sum[i];
    for (int i = 0; i < 3; ++i)
        p[i] -= sum[i] / std::sqrt(sumLength) * s;
    const int slot = uvOffset == 24u ? 0 : 2;
    return {p[0], p[1], p[2], (static_cast<float>(v.uv[slot]) + static_cast<float>(v.tangent[3]) / 255.f) / 1024.f,
        (static_cast<float>(v.uv[slot + 1]) + static_cast<float>(v.binormal[3]) / 255.f) / 1024.f};
}

// The depth of the kSplit rectangle.
inline float splitDepth(const vk_frame::Wallmarks& w)
{
    Vertex v{{kSplitCentre[0], kSplitCentre[1], kSplitCentre[2]}, {}, {}, {}, {}};
    std::memcpy(v.normal, kNormal, sizeof(v.normal));
    return 0.5f * (ndcDepth(shifted(w, v, 24).z) + ndcDepth(shifted(w, v, 24, true).z));
}

struct Image
{
    std::vector<uint8_t> albedo, scored;
    size_t changed = 0, unscored = 0;
};

inline Image expected(const Scene& s, const Tolerance& t, Control control = Control::None)
{
    Image out{std::vector<uint8_t>(kPixels * 4), std::vector<uint8_t>(kPixels, 1)};
    for (size_t at = 0; at < kPixels; ++at)
        std::memcpy(&out.albedo[at * 4], kAlbedo, 4);
    const Texture textures[kImages]{texture(0), texture(1)};
    for (uint32_t i = 0; i < s.marks.count; ++i)
    {
        const vk_frame::LevelDraw& d = s.marks.draws[i];
        for (uint32_t first = 0; first < d.indexCount; first += 3)
        {
            Point p[3];
            for (int k = 0; k < 3; ++k)
                p[k] = shifted(s.marks, s.vertices[d.baseVertex + s.indices[d.firstIndex + first + k]], d.uvOffset,
                    control == Control::PinnedNormal);
            triangle(p, control != Control::CullNone, t.edgePx, out.scored,
                [&](size_t at, float ndc, float u, float v) {
                    const uint32_t px = static_cast<uint32_t>(at % kWidth), py = static_cast<uint32_t>(at / kWidth);
                    const bool occluded = control != Control::NoOccluder && kOccluder.contains(px, py);
                    const float stored = occluded ? ndcDepth(kOccluderZ)
                        : kSplit.contains(px, py) ? splitDepth(s.marks)
                                                  : ndcDepth(kReceiverZ);
                    if (ndc > stored)
                        return;
                    if (control != Control::NoBackground && kBackground.contains(px, py))
                        return;
                    const std::array<float, 4> c = sample(textures[d.image], u, v, false);
                    for (int k = 0; k < 3; ++k)
                    {
                        const float dst = static_cast<float>(out.albedo[at * 4 + k]) / 255.f;
                        out.albedo[at * 4 + k] =
                            static_cast<uint8_t>(std::lround((c[k] * c[3] + dst * (1.f - c[3])) * 255.f));
                    }
                });
        }
    }
    for (size_t at = 0; at < kPixels; ++at)
    {
        out.changed += std::memcmp(&out.albedo[at * 4], kAlbedo, 4) != 0;
        out.unscored += !out.scored[at];
    }
    return out;
}

inline uint32_t differing(const Image& want, const std::vector<uint8_t>& got, const Tolerance& t)
{
    uint32_t wrong = 0;
    for (size_t at = 0; at < kPixels; ++at)
    {
        if (!want.scored[at])
            continue;
        bool bad = got[at * 4 + 3] != want.albedo[at * 4 + 3]; // gloss is masked: exact
        for (int c = 0; c < 3; ++c)
            bad |= std::abs(int{got[at * 4 + c]} - int{want.albedo[at * 4 + c]}) > t.albedoCodes;
        wrong += bad;
    }
    return wrong;
}
}
