#pragma once

#include "level_peaks.h"
// N7 local-light receiver stream (B). Standalone standard C++20 header
// (C++ standard library + level_catalog.h / level_lighting.h /
// level_model_surface.h / level_shadow.h only): no D3D/DXGI/Vulkan/engine
// types appear here and level_view.h is NOT included by this header.
// level_view.h includes this header instead and appends one
// level_local::Stream local{} at the very end of level_view::View after
// meadow, so the producer, both render adapters and the observer validate
// the same words. Additive only: every earlier mode keeps its exact
// previous bytes.
//
// One Volume is one shadowed local light of one playback view. ordinal is
// the light's index in level_lighting::Stream::lights inside the contiguous
// shadow==1 prefix, edge is the physical shadow tile edge in texels,
// graph is the shared level_shadow::Cascade draw graph whose transform is
// the world->light clip X.S.combine (projection built by
// optimize_smap_size), shadow maps camera view to the standalone tile
// normalized [0,1] (1 px inset, .5 texel offset, no atlas placement) and
// lmap maps camera view to the projected texture keeping the R4 .5/atlas
// atlas shift. All three are row-major row-vector float4x4. A real
// physical D3D12 depth array may scale the normalized tile UV by
// edge/arrayEdge; that scaling lives in the backend, never here. No R4
// input is injected: every word comes from the validated streams.
//
// Texel adjust (standalone-tile form of r4_rendertarget_accum_spot.cpp):
// d=(edge-2)/edge for shadow else 1; dx=dy=1/edge for shadow else 0;
// texel=.5/edge for shadow else .5/atlas; rows (.5*d,0,0,0),
// (0,-.5*d,0,0), (0,0,DEPTH_SCALE,0),
// (.5*d+dx+texel,.5*d+dy+texel,DEPTH_BIAS,1), with
// DEPTH_SCALE=asfloat(0x3f800054) ~1.00001 (ps_r2_ls_depth_scale) and
// DEPTH_BIAS=asfloat(0xb851b717) ~-0.00005 (ps_r2_ls_depth_bias).
//
// validate() is the strict fail-closed check. Inactive streams are valid
// exactly with generation zero, no cookie, no cookie2, a zero mask and no
// volumes, regardless of
// the lighting stream. Active streams require a nonzero generation matched
// by an active lighting stream, a ready native catalog, an exact 1:1 ordered
// shadow prefix (volumes.size() equals the leading shadow==1 count,
// volume[i].ordinal == i, every prefix kind Spot/OmniFace, no other shadow
// flags anywhere), at most kMaxVolumes volumes, an empty prefix staying
// legal, reference edges 1024..1536 or validated preset bounds per volume,
// validateDraws() per graph with at
// most 65536 statics+treeBatches+dynamic draws summed over all volumes,
// one shared cookie (validateImage, any name) when the prefix holds a
// shadowed Spot and none when it holds only OmniFace; a second distinct
// spot cookie (cookie2, validateImage, any name, identity- and
// content-distinct from cookie: same bytes under another name canonicalize
// onto cookie, while equal hash with any content or metadata mismatch fails
// as cookie_hash_collision) appears only with a second distinct Spot,
// with cookie2Mask bit i set iff volume i uses cookie2 (never on
// OmniFace, the first Spot or out of range; zero iff cookie2 is null).
// Every
// graph/shadow/lmap word is finite; graph.transform keeps the perspective
// clip shape (fourth-column XYZ unit, first three XYZ axis columns of
// positive length and mutually perpendicular, never affine); its fourth
// column matches the view-space light direction rotated to world and the
// view-space light position projects through it to x,y,w = 0. Both
// receivers satisfy the independent forward relation
// lighting.view * receiver = graph.transform * texelAdjust in
// double-precision standard row-vector products within
// .0002 + .00001 * (sum of |terms|) per element, which is what rejects a
// swapped receiver, a wrong inset or a malformed matrix. The column-shape
// gate applies to graph.transform only: shadow/lmap inherit the
// perspective shape through the forward relation, which fully determines
// them, so no second shape gate is observable there. inspect selects the
// full draw-graph and image rehash (true) or the O(1) metadata path
// (false). No allocation, no exceptions.
// Author: Muse Spark 1.3 (Meta, T3 Code)

#include <bitset>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

#include "level_catalog.h"
#include "level_cone.h"
#include "level_lighting.h"
#include "level_model_surface.h"
#include "level_shadow.h"

namespace level_local {

inline constexpr uint32_t kMaxVolumes = 80;
// Lamp batching (lead 413), by Claude Sonnet 5.6. kMaxVolumes is one batch: the slices of the shadow array.
// Interactive play draws up to kMaxBatches batches per view; the measured worst case is 209 entries (3 batches).
inline constexpr uint32_t kMaxBatches = 8;
inline constexpr uint32_t kMaxTotalVolumes = kMaxBatches * kMaxVolumes;
// Refused lights only remove whole lights, which never adds a batch to greedy packing.
inline constexpr uint32_t kBatchSlots = kMaxBatches;
// One bit per shadow volume of the whole view.
using CookieMask = std::bitset<kMaxTotalVolumes>;
static_assert(kMaxVolumes > 64 && kMaxVolumes <= 128, "the logged mask has a low and a high word");
inline uint64_t maskLow(const CookieMask& mask) noexcept { return (mask & CookieMask(~0ULL)).to_ullong(); }
inline uint64_t maskHigh(const CookieMask& mask) noexcept { return ((mask >> 64) & CookieMask(~0ULL)).to_ullong(); } // diagnostics: first 128 volumes
inline constexpr uint32_t kMinEdge = 1024;
inline constexpr uint32_t kMaxEdge = 1536;
inline constexpr uint32_t kAtlasSize = 3072;

// OGSR preview by GPT-6.3 Astra (Codex). R4's atlas determines the
// projector offset. The independent D3D12 array bounds each light tile.
inline constexpr uint32_t kPreviewMinEdge = 256;
inline constexpr uint32_t kPreviewMaxEdge = 2048;
// Lead item 202: the range a player's ssfx_shadows asks for, held inside what
// the native array has. maximum is already limited by the R4 atlas.
struct Edges {
    uint32_t minimum, maximum;
};
constexpr Edges substitutedEdges(uint32_t minimum, uint32_t maximum) noexcept {
    const uint32_t high = maximum > kPreviewMaxEdge ? kPreviewMaxEdge :
        maximum < kPreviewMinEdge ? kPreviewMinEdge : maximum;
    const uint32_t low = minimum < kPreviewMinEdge ? kPreviewMinEdge : minimum;
    return {low > high ? high : low, high};
}

struct Sizes {
    uint32_t atlas = kAtlasSize;
    uint32_t array = kMaxEdge;
    uint32_t minimum = kMinEdge;

    constexpr bool operator==(const Sizes&) const noexcept = default;
    constexpr bool valid() const noexcept {
        if (minimum == kMinEdge)
            return *this == Sizes{};
        return minimum == kPreviewMinEdge && (array == kMaxEdge || array == kPreviewMaxEdge) &&
            (atlas == 2048 || atlas == 2560 || atlas == 3072 || atlas == 4096);
    }
    constexpr bool accepts(uint32_t edge) const noexcept {
        return edge >= minimum && edge <= array;
    }
};
// A light keeps its cached edge while the new one is within 1%, so the kept value
// can lie outside the substituted range (lead item 255).
constexpr uint32_t clampEdge(uint32_t edge, uint32_t minimum, uint32_t maximum) noexcept {
    return edge < minimum ? minimum : edge > maximum ? maximum : edge;
}
// Sizes for the player's r__smap_lights_size and ssfx_shadows.x/.y (lead items
// 202, 232). Options inside the reference profile keep it, except in
// interactive runs, whose lights may cache an edge from an earlier setting.
constexpr Sizes optionSizes(uint32_t atlas, float minimum, float maximum, bool interactive) noexcept {
    const bool wide = maximum > static_cast<float>(kMaxEdge);
    if (!interactive && atlas == kAtlasSize && minimum >= static_cast<float>(kMinEdge) && !wide)
        return {};
    return {atlas, wide ? kPreviewMaxEdge : kMaxEdge, kPreviewMinEdge};
}
inline constexpr uint64_t kMaxTotalDraws = 65536;

struct Volume {
    uint32_t ordinal = 0;
    uint32_t edge = 0;
    level_shadow::Cascade graph{};
    float shadow[16]{};
    float lmap[16]{};
    // A further face of the same source light as the previous volume. Set by the harvest, which
    // knows the lights; the light rows' colour differs per face (LOD) and cannot tell.
    bool sameLight = false;
    // Light cone (r2_volumetric_lights) of a lamp R4 marks volumetric. Only with Stream::cones.
    level_cone::Cone cone{};
};

// Called after a face of the light whose first volume is `first` was added.
inline void joinFace(std::vector<Volume>& volumes, size_t first) noexcept {
    if (volumes.size() > first + 1)
        volumes.back().sameLight = true;
}

struct Stream {
    bool active = false;
    uint32_t generation = 0;
    std::vector<Volume> volumes{};
    std::shared_ptr<const level_model_surface::Image> cookie{};
    // Second distinct projected spot image of the same view. Null when the
    // prefix holds zero or one distinct spot cookie; cookie2Mask bit i
    // (below kMaxVolumes) is set iff shadow volume i uses cookie2, indexed by the
    // original ordinal.
    std::shared_ptr<const level_model_surface::Image> cookie2{};
    CookieMask cookie2Mask{};
    Sizes sizes{};
    // r2_volumetric_lights is on for this view; the cone target exists then, cones or not.
    bool cones = false;
    float coneTan[2]{}; // tangents of half the view's horizontal and vertical angle
};

// Batches of the shadow volumes of a view. Batch k draws volumes and light rows
// [k ? end[k-1] : 0, end[k]); the last one also draws the unshadowed rows. Never splits the faces of one
// light. At or below kMaxVolumes there is exactly one batch.
struct Batches {
    uint32_t count = 0;
    uint32_t end[kBatchSlots]{};
    constexpr uint32_t first(uint32_t k) const noexcept { return k == 0 ? 0u : end[k - 1]; }
};

inline bool planBatches(const std::vector<Volume>& volumes, Batches& out) noexcept {
    out = {};
    const size_t total = volumes.size();
    if (total <= kMaxVolumes) {
        out.count = 1;
        out.end[0] = static_cast<uint32_t>(total);
        return true;
    }
    size_t start = 0;
    for (size_t i = 0; i < total;) {
        size_t faces = 1;
        while (i + faces < total && volumes[i + faces].sameLight)
            ++faces;
        if (faces > 6)
            return false;
        if (i + faces - start > kMaxVolumes) {
            if (out.count + 1 >= kBatchSlots)
                return false;
            out.end[out.count++] = static_cast<uint32_t>(i);
            start = i;
        }
        i += faces;
    }
    out.end[out.count++] = static_cast<uint32_t>(total);
    return true;
}

// Shader constants of one volume's cone. The slice counts from the first volume of the batch that is in the
// shadow array when the cone is drawn.
inline level_cone::Constants coneRow(const Stream& s, const level_lighting::Light& light, uint32_t volume,
                                     uint32_t firstOfBatch) noexcept {
    const Volume& v = s.volumes[volume];
    return level_cone::constants(v.cone, v.shadow, light, volume - firstOfBatch, v.edge, s.sizes.array, s.coneTan);
}

// Portable failure diagnosis for validate(): reason names the first failed
// guard with a stable token, index the offending volume or light ordinal,
// or kNoIndex when no single entry offends. Reset to ok/kNoIndex on entry,
// so success reports ok. Trivial string_view tokens by value only, no
// allocation, so both validate overloads stay noexcept and engine adapters
// can log the token directly.
// Diagnostic by Muse Spark 1.3 (Meta, T3 Code).
inline constexpr size_t kNoIndex = static_cast<size_t>(-1);

struct Diagnosis {
    std::string_view reason = "ok";
    size_t index = kNoIndex;
};

// Identical projected-cookie content ignoring only the name: equal hash,
// width, height, format, levels and all tight bytes. The producer uses it
// to canonicalize resolves of one texture under different names onto one
// cookie; the validator uses it to tell a missed canonicalization (same
// content under two cookies) from a hash collision (same hash, content or
// metadata differs). Pointer identity stays the caller's fast path, so this
// runs only after pointers differ. No allocation.
inline bool sameImageContent(const level_model_surface::Image& a,
                             const level_model_surface::Image& b) noexcept {
    if (a.hash != b.hash)
        return false;
    if (a.width != b.width || a.height != b.height || a.levels != b.levels)
        return false;
    if (a.format != b.format)
        return false;
    if (a.bytes.size() != b.bytes.size())
        return false;
    if (a.bytes.empty())
        return true;
    return std::memcmp(a.bytes.data(), b.bytes.data(), a.bytes.size()) == 0;
}

// The projected-cookie slots of one view. third and collision leave the stream
// unchanged; a third distinct image is the caller's decision.
// A third distinct cookie is drawn with the first one only in native-only
// interactive play; hybrid and replays refuse it.
constexpr bool substituteThirdCookie(bool interactive, bool nativeOnly) noexcept { return interactive && nativeOnly; }

enum class CookieSlot : uint32_t { first, second, third, collision };

// idx is the shadow volume's ordinal, below kMaxVolumes. aliasMemo holds the
// one proven alias of the first cookie for the view.
inline CookieSlot placeCookie(Stream& stream, const std::shared_ptr<const level_model_surface::Image>& image,
                              uint32_t idx, std::shared_ptr<const level_model_surface::Image>* aliasMemo) noexcept {
    if (stream.cookie == nullptr)
        stream.cookie = image;
    if (stream.cookie == image || (aliasMemo != nullptr && *aliasMemo == image))
        return CookieSlot::first;
    if (sameImageContent(*stream.cookie, *image)) {
        if (aliasMemo != nullptr)
            *aliasMemo = image;
        return CookieSlot::first;
    }
    if (stream.cookie->hash == image->hash)
        return CookieSlot::collision;
    if (stream.cookie2 == nullptr)
        stream.cookie2 = image;
    else if (stream.cookie2 != image && !sameImageContent(*stream.cookie2, *image))
        return stream.cookie2->hash == image->hash ? CookieSlot::collision : CookieSlot::third;
    stream.cookie2Mask.set(idx);
    return CookieSlot::second;
}

namespace detail {

inline constexpr float kDepthScale = std::bit_cast<float>(0x3f800054u);
inline constexpr float kDepthBias = std::bit_cast<float>(0xb851b717u);
inline constexpr double kUnitTolerance = 1e-4;
inline constexpr double kCosTolerance = 1e-3;
inline constexpr double kDirTolerance = 1e-3;
inline constexpr double kAbsFloor = 0.0002;
inline constexpr double kRelTerm = 0.00001;

inline double columnLength(const float m[16], int col) noexcept {
    const double x = static_cast<double>(m[col]);
    const double y = static_cast<double>(m[col + 4]);
    const double z = static_cast<double>(m[col + 8]);
    return std::sqrt(x * x + y * y + z * z);
}

inline double columnDot(const float m[16], int a, int b) noexcept {
    return static_cast<double>(m[a]) * static_cast<double>(m[b]) +
           static_cast<double>(m[a + 4]) * static_cast<double>(m[b + 4]) +
           static_cast<double>(m[a + 8]) * static_cast<double>(m[b + 8]);
}

// Perspective clip shape of a world->light clip matrix: finite words,
// unit fourth-column XYZ (the world light direction, which also rejects
// the affine/orthographic form whose fourth column is (0,0,0)), positive
// first-three column XYZ lengths and mutually perpendicular axis columns.
inline bool checkClipShape(const float m[16]) noexcept {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i]))
            return false;
    }
    const double l3 = columnLength(m, 3);
    if (!(l3 > 0.0) || std::fabs(l3 - 1.0) > kUnitTolerance)
        return false;
    double len[3] = {columnLength(m, 0), columnLength(m, 1), columnLength(m, 2)};
    for (int i = 0; i < 3; ++i) {
        if (!(len[i] > 1e-6) || !std::isfinite(len[i]))
            return false;
    }
    const int pairs[3][2] = {{0, 1}, {0, 2}, {1, 2}};
    for (const auto& p : pairs) {
        const double cos = std::fabs(columnDot(m, p[0], p[1])) / (len[p[0]] * len[p[1]]);
        if (!(cos <= kCosTolerance))
            return false;
    }
    return true;
}

// Standalone-tile texel adjust of the brief, row-major float.
inline void texelAdjust(uint32_t edge, bool shadow, float t[16], uint32_t atlas = kAtlasSize) noexcept {
    double d, dx, dy, tex;
    if (shadow) {
        d = static_cast<double>(edge - 2) / static_cast<double>(edge);
        dx = 1.0 / static_cast<double>(edge);
        dy = dx;
        tex = 0.5 / static_cast<double>(edge);
    } else {
        d = 1.0;
        dx = 0.0;
        dy = 0.0;
        tex = 0.5 / static_cast<double>(atlas);
    }
    t[0] = static_cast<float>(0.5 * d);
    t[1] = 0.0f;
    t[2] = 0.0f;
    t[3] = 0.0f;
    t[4] = 0.0f;
    t[5] = static_cast<float>(-0.5 * d);
    t[6] = 0.0f;
    t[7] = 0.0f;
    t[8] = 0.0f;
    t[9] = 0.0f;
    t[10] = kDepthScale;
    t[11] = 0.0f;
    t[12] = static_cast<float>(0.5 * d + dx + tex);
    t[13] = static_cast<float>(0.5 * d + dy + tex);
    t[14] = kDepthBias;
    t[15] = 1.0f;
}

// Exact forward relation lighting.view * receiver = graph * adjust in
// double-precision standard row-vector products, per element within
// .0002 + .00001 * (sum of |terms| of both sides): tight on rotation
// rows, loose on translated rows, which is what keeps a swapped receiver
// or a wrong inset failing while large worlds pass.
inline bool checkForward(const float v[16], const float r[16], const float g[16],
                         const float t[16]) noexcept {
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            double left = 0.0, right = 0.0, scale = 0.0;
            for (int k = 0; k < 4; ++k) {
                const double p = static_cast<double>(v[i * 4 + k]) * static_cast<double>(r[k * 4 + j]);
                const double q = static_cast<double>(g[i * 4 + k]) * static_cast<double>(t[k * 4 + j]);
                left += p;
                right += q;
                scale += std::fabs(p) + std::fabs(q);
            }
            if (!(std::fabs(left - right) <= kAbsFloor + kRelTerm * scale))
                return false;
        }
    }
    return true;
}

// Graph/light-frame agreement: the graph fourth column is the view-space
// light direction rotated to world, and the view-space light position
// projects through the graph to x,y,w = 0 (row-vector convention).
inline bool checkLightFrame(const float g[16], const level_lighting::Light& light,
                            const float v[16]) noexcept {
    // Rigid inverse of the view: transpose rotation, translation -t*R'.
    double w[16];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
            w[i * 4 + j] = static_cast<double>(v[j * 4 + i]);
        w[i * 4 + 3] = 0.0;
    }
    for (int j = 0; j < 3; ++j) {
        double s = 0.0;
        for (int k = 0; k < 3; ++k)
            s += static_cast<double>(v[12 + k]) * static_cast<double>(v[j * 4 + k]);
        w[12 + j] = -s;
    }
    w[15] = 1.0;
    // Direction to world (rotation only), renormalized.
    double dw[3] = {0.0, 0.0, 0.0};
    for (int j = 0; j < 3; ++j) {
        for (int k = 0; k < 3; ++k)
            dw[j] += static_cast<double>(light.direction[k]) * w[k * 4 + j];
    }
    const double dl = std::sqrt(dw[0] * dw[0] + dw[1] * dw[1] + dw[2] * dw[2]);
    if (!(dl > 1e-6))
        return false;
    const int col[3] = {3, 7, 11};
    for (int c = 0; c < 3; ++c) {
        if (!(std::fabs(static_cast<double>(g[col[c]]) - dw[c] / dl) <= kDirTolerance))
            return false;
    }
    // Position to world, then through the graph.
    double pw[4] = {0.0, 0.0, 0.0, 1.0};
    for (int j = 0; j < 3; ++j) {
        double s = 0.0;
        for (int k = 0; k < 3; ++k)
            s += static_cast<double>(light.position[k]) * w[k * 4 + j];
        pw[j] = s + w[12 + j];
    }
    const int want[3] = {0, 1, 3};
    for (int n = 0; n < 3; ++n) {
        const int j = want[n];
        double q = 0.0, scale = 0.0;
        for (int k = 0; k < 4; ++k) {
            const double p = pw[k] * static_cast<double>(g[k * 4 + j]);
            q += p;
            scale += std::fabs(p);
        }
        if (!(std::fabs(q) <= kAbsFloor + kRelTerm * scale))
            return false;
    }
    return true;
}

} // namespace detail

// Diagnosing strict check: every guard of the frozen contract below, with
// the first failure recorded in diag (stable token per guard, offending
// volume or light ordinal, kNoIndex when no single entry offends). Check
// order and conditions match the contract exactly; combined conditions are
// only split so each guard keeps its own token.
inline bool validate(const Stream& s, const level_lighting::Stream& lights,
                     const level_catalog::Catalog& cat, uint32_t imageCount, bool inspect,
                     Diagnosis& diag) noexcept {
    diag.reason = "ok";
    diag.index = kNoIndex;
    const auto fail = [&](std::string_view token, size_t index) noexcept {
        diag.reason = token;
        diag.index = index;
        return false;
    };
    if (!s.sizes.valid() || (!s.active && s.sizes != Sizes{}))
        return fail("invalid_shadow_sizes", kNoIndex);
    if (!s.active) {
        if (s.generation != 0u)
            return fail("inactive_generation", kNoIndex);
        if (!s.volumes.empty())
            return fail("inactive_volumes", kNoIndex);
        if (s.cookie != nullptr)
            return fail("inactive_cookie", kNoIndex);
        if (s.cookie2 != nullptr)
            return fail("inactive_cookie2", kNoIndex);
        if (s.cookie2Mask.any())
            return fail("inactive_cookie2_mask", kNoIndex);
        if (s.cones)
            return fail("inactive_cones", kNoIndex);
        return true;
    }
    if (s.generation == 0u)
        return fail("zero_generation", kNoIndex);
    if (s.cones && !(std::isfinite(s.coneTan[0]) && s.coneTan[0] > 0.f && std::isfinite(s.coneTan[1]) && s.coneTan[1] > 0.f))
        return fail("cone_view_angle", kNoIndex);
    if (!lights.active)
        return fail("lighting_inactive", kNoIndex);
    if (lights.generation == 0u)
        return fail("lighting_generation_zero", kNoIndex);
    if (lights.generation != s.generation)
        return fail("lighting_generation_mismatch", kNoIndex);
    for (float f : lights.view) {
        if (!std::isfinite(f))
            return fail("lighting_view_nonfinite", kNoIndex);
    }
    if (!cat.ready)
        return fail("catalog_not_ready", kNoIndex);
    if (!cat.nativeMode)
        return fail("catalog_not_native", kNoIndex);
    // Contiguous shadow==1 prefix: its length is the volume count, no
    // shadow flag may hide past an unshadowed light, and no flag but 0/1
    // is legal anywhere.
    size_t prefix = 0;
    while (prefix < lights.lights.size() && lights.lights[prefix].shadow == 1u)
        ++prefix;
    for (size_t li = 0; li < lights.lights.size(); ++li) {
        if (lights.lights[li].shadow > 1u)
            return fail("light_shadow_flag", li);
    }
    for (size_t i = prefix; i < lights.lights.size(); ++i) {
        if (lights.lights[i].shadow == 1u)
            return fail("shadow_not_prefix", i);
    }
    for (size_t i = 0; i < prefix; ++i) {
        const auto kind = lights.lights[i].kind;
        if (kind != level_lighting::Kind::Spot && kind != level_lighting::Kind::OmniFace)
            return fail("light_kind", i);
    }
    if (s.volumes.size() != prefix)
        return fail("volume_count", s.volumes.size() < prefix ? s.volumes.size() : prefix);
    Batches batches;
    for (size_t i = 0, faces = 1; i < prefix; ++i) {
        faces = s.volumes[i].sameLight ? faces + 1 : 1;
        if (s.volumes[i].sameLight && (i == 0 || faces > 6 || lights.lights[i].kind != level_lighting::Kind::OmniFace ||
                lights.lights[i - 1].kind != level_lighting::Kind::OmniFace))
            return fail("light_group", i);
    }
    if (prefix > kMaxTotalVolumes || !planBatches(s.volumes, batches))
        return fail("too_many_volumes", prefix);
    // First shared cookie for a shadowed Spot, none for OmniFace only; an
    // optional second distinct cookie covers exactly one more Spot identity.
    bool anySpot = false;
    size_t firstSpot = prefix;
    for (size_t i = 0; i < prefix; ++i) {
        if (lights.lights[i].kind == level_lighting::Kind::Spot) {
            if (!anySpot)
                firstSpot = i;
            anySpot = true;
        }
    }
    if (anySpot) {
        if (s.cookie == nullptr)
            return fail("cookie_missing", kNoIndex);
        if (!level_model_surface::validateImage(*s.cookie, inspect))
            return fail("cookie_invalid", kNoIndex);
        if (s.cookie2 == nullptr) {
            if (s.cookie2Mask.any())
                return fail("cookie2_mask_without_cookie2", kNoIndex);
        } else {
            if (!level_model_surface::validateImage(*s.cookie2, inspect))
                return fail("cookie2_invalid", kNoIndex);
            if (s.cookie2 == s.cookie)
                return fail("cookie2_alias", kNoIndex);
            if (sameImageContent(*s.cookie2, *s.cookie))
                return fail("cookie2_hash_duplicate", kNoIndex);
            if (s.cookie2->hash == s.cookie->hash)
                return fail("cookie_hash_collision", kNoIndex);
            if (s.cookie2Mask.none())
                return fail("cookie2_mask_empty", kNoIndex);
        }
    } else {
        if (s.cookie != nullptr)
            return fail("unexpected_cookie", kNoIndex);
        if (s.cookie2 != nullptr)
            return fail("unexpected_cookie2", kNoIndex);
        if (s.cookie2Mask.any())
            return fail("unexpected_cookie2_mask", kNoIndex);
    }
    // Mask shape: zero iff no cookie2; no bit on OmniFace, the first Spot
    // or out of range.
    if (s.cookie2 == nullptr) {
        if (s.cookie2Mask.any())
            return fail("cookie2_mask_without_cookie2", kNoIndex);
    } else {
        for (size_t i = 0; i < kMaxTotalVolumes; ++i) {
            if (!s.cookie2Mask.test(i))
                continue;
            if (i >= prefix)
                return fail("cookie2_mask_range", i);
            if (lights.lights[i].kind != level_lighting::Kind::Spot)
                return fail("cookie2_mask_non_spot", i);
            if (i == firstSpot)
                return fail("cookie2_mask_first_spot", i);
        }
    }
    uint64_t total = 0;
    for (size_t i = 0; i < prefix; ++i) {
        const Volume& v = s.volumes[i];
        if (v.ordinal != static_cast<uint32_t>(i))
            return fail("ordinal_mismatch", i);
        if (!s.sizes.accepts(v.edge))
            return fail("edge_range", i);
        if (v.cone.active && (!s.cones || !level_cone::usable(v.cone)))
            return fail("cone_invalid", i);
        for (int k = 0; k < 16; ++k) {
            if (!std::isfinite(v.shadow[k]))
                return fail("shadow_nonfinite", i);
            if (!std::isfinite(v.lmap[k]))
                return fail("lmap_nonfinite", i);
        }
        if (!detail::checkClipShape(v.graph.transform))
            return fail("clip_shape", i);
        if (!detail::checkLightFrame(v.graph.transform, lights.lights[i], lights.view))
            return fail("light_frame", i);
        float shadowAdjust[16]{};
        float lmapAdjust[16]{};
        detail::texelAdjust(v.edge, true, shadowAdjust);
        detail::texelAdjust(v.edge, false, lmapAdjust, s.sizes.atlas);
        if (!detail::checkForward(lights.view, v.shadow, v.graph.transform, shadowAdjust))
            return fail("shadow_relation", i);
        if (!detail::checkForward(lights.view, v.lmap, v.graph.transform, lmapAdjust))
            return fail("lmap_relation", i);
        if (!level_shadow::validateDraws(v.graph, cat, imageCount, inspect))
            return fail("draws_invalid", i);
        // The draw cap is per batch.
        for (uint32_t k = 1; k < batches.count; ++k)
            if (i == batches.first(k))
                total = 0;
        total += static_cast<uint64_t>(v.graph.statics.size()) + v.graph.treeBatches + v.graph.dynamic;
        level_peaks::note(level_peaks::List::local_total, static_cast<size_t>(total), kMaxTotalDraws);
        if (total > kMaxTotalDraws)
            return fail("total_draws_exceeded", i);
    }
    return true;
}

// Frozen contract without diagnosis: existing callers continue unchanged.
inline bool validate(const Stream& s, const level_lighting::Stream& lights,
                     const level_catalog::Catalog& cat, uint32_t imageCount, bool inspect) noexcept {
    Diagnosis unused;
    return validate(s, lights, cat, imageCount, inspect, unused);
}

} // namespace level_local
