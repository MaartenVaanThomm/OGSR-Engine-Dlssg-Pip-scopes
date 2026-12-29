#pragma once
#include "../../Include/r5_diag_gate.h"

#include "../../Include/level_recover.h"
#include "../../Include/level_peaks.h"
// N6 M2 skinned-object producer (-level_skin, exact argv switch).
// Included from the engine PCH context (r__dsgraph_render.cpp directly,
// level_live_bridge.h for the R4 translation units); never from a backend
// header.
//
// Scope: the already-sorted immediate dynamic list at priority 0, pass 0,
// phase NORMAL, i.e. exactly the candidates the N6 M1 rigid producer
// classifies. With the exact -level_skin switch on top of a valid
// -level_rigid pairing (and therefore the whole N3/N4 live chain plus its
// native live or R4 control mode), every non-RM_SINGLE skeleton of that
// selection becomes a skin draw of the same view; the RM_SINGLE parts stay
// with -level_rigid. Nothing else in this file runs without the switch.
//
// For each selected draw the producer reads only the CPU replicas the loader
// already keeps (CSkeletonX::skinReplica: the typed vertBoned1W..4W float
// block and the whole u16 index replica; no mapped upload, no hardware read)
// and rebuilds the paired-profile mesh the way FSkinned.cpp builds
// vertHW_1W..4W for the same rows: source normals are normalize_safe'd and
// q_N quantized (floor((v+1)*127.5), clamped, decoded to 2*q/255-1), weights
// are quantized as float(floor(w*255+.5))/255 with the residual reconstructed
// by sequential float32 subtraction (2W keeps the residual on slot 0, the
// shader's lerp(0,1,w); 3W/4W put the explicit weights first and the residual
// last), and missing slots stay zero. The residual is never repaired or
// renormalized, so the synthetic negative 3W residual survives exactly as
// skin.h sees it. joints/weights are the shader's own semantic order, never
// the packed colour order.
//
// The selected index window is exactly the one _Render passes for this LOD:
// the PM slide window for calcLOD(ssa) at its absolute offset, or the full ST
// range; the world matrix is item.Matrix (skinning keeps the object world and
// applies the palette itself). The palette is the real current CPU constant
// row block: boneCount = CSkeletonX::skinBones() = RMS_bonecount = highest
// referenced joint + 1 (never BonesUsed.size()), 1..128 for this profile, 3
// float4 rows per bone written exactly as fill_array uploads them. Never
// truncated; a part over 128 bones or outside RM_SKINNING_1B..4B fails the
// view loudly instead of being approximated removed or shrunk.
//
// Immutable geometry is shared per real replica identity: the key is the
// reference-counted shared-memory block pair plus the row/index counts and
// the influence count, and each cache entry retains the replica handle, so a
// freed replica's address can never be mistaken for a later unrelated block
// (ownership, never a stale pointer). The cache lives for one level
// generation and is dropped on level load and unload.
//
// Continuity is the M1 rule with the bone field replaced by the palette size:
// only the last accepted consecutive DEVICE frame of the same generation and
// view reuses its world and current palette as previous (history=true) for an
// unchanged (object, lifetime, model, child, mesh, paletteSize) key; every
// other draw gets previous = world and previousPalette = palette bitwise and
// history=false. A rejected resolve mutates nothing and fails the commit.
//
// After acceptance each view logs exactly one row after its LEVELRIGIDKEY row:
//   LEVELSKIN <dev> <pip|main> <selected> <history> <digest16> <keyDigest16>
// where digest/keyDigest are the frozen level_skin helpers over the submitted
// stream and selected is that view's draw count, which must equal the
// LEVELRIGID multi count of the same view. Errors are loud and fail closed
// (one LEVELIVE error line, never a silent fallback to a narrower mode).
//
// N6 M3 hands: the same immutable geometry cache and packing are reused by the
// first-person hand producer through geometryForHands(), which reports a
// rejected resolve through an error token instead of failing this stream, so a
// hands-only error can never poison the world skin state. The M2 behavior of
// geometryFor() (cache, tokens, fail-closed) is unchanged.
//
// Authors: DeepSeek V4.1 Flash 1017 (deepseek)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <limits>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../Include/level_live.h"
#include "../../Include/level_rigid.h"
#include "../../Include/level_skin.h"
#include "../../Include/level_view.h"

#ifndef LEVEL_SKIN_BRIDGE_CORE_ONLY
#include <shellapi.h>

#include "../xrRender/SkeletonX.h"
#include "level_interactive.h"
#endif

namespace level_skin_bridge
{

// Frozen draw-list limit of level_skin::validate (draws per view, empty
// included). Checked before any allocation so a runaway list fails, not grows.
constexpr uint32_t kMaxDraws = 4096u;
// Distinct immutable meshes kept for one level generation. Each entry owns the
// replica blocks it was built from, so the bound is real memory: a runaway
// list fails closed instead of growing without limit. The cap matches the
// frozen per-view draw limit of level_skin::validate.
constexpr uint32_t kMaxGeometry = 4096u;
// Paired profile limits: one palette row block per view draw, 1..128 bones.
constexpr uint32_t kMaxBones = 128u;
// M1 vertex-block limit of one replica (rows of the local vertex block).
constexpr uint32_t kMaxRows = 65536u;

// Pure packing core: the exact float expressions FSkinned.cpp uses when it
// builds vertHW_1W..4W, kept free of engine types so the producer and a CPU
// test share one implementation. Nothing here allocates or reads state.
namespace core
{

// u8(clampr(iFloor(w * 255.f + .5f), 0, 255)) of the vertHW setters, without
// the clamp: the producer already rejected a source weight outside [0,1], and
// w == 1 quantizes to 255 exactly.
inline float quantizeWeight(float w)
{
    return static_cast<float>(static_cast<int>(std::floor(w * 255.f + 0.5f))) / 255.f;
}

// u8(clampr(iFloor((v + 1.f) * 127.5f), 0, 255)) of q_N.
inline uint8_t quantizeNormal(float v)
{
    const int q = static_cast<int>(std::floor((v + 1.f) * 127.5f));
    return static_cast<uint8_t>(q < 0 ? 0 : (q > 255 ? 255 : q));
}

// The shader's unpack_normal: 2 * (q / 255) - 1.
inline float decodeNormal(uint8_t q)
{
    return (2.f * static_cast<float>(q)) / 255.f - 1.f;
}

// Fvector::normalize_safe: sqrt(1 / square_magnitude) scaling, leaving a
// degenerate vector untouched, exactly as the vertHW setters do before q_N.
inline void normalizeSafe(float n[3])
{
    const float magnitude = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    if (magnitude > std::numeric_limits<float>::min())
    {
        const float scale = std::sqrt(1.f / magnitude);
        n[0] *= scale;
        n[1] *= scale;
        n[2] *= scale;
    }
}

// By GPT-6.3 Astra (Codex). R4 FSkinned.cpp saturates
// the stored byte weights. Clamp finite source values before multiplication
// to avoid integer overflow. Leave implicit residuals and replay untouched.
// M3 (lead 27), Claude Sonnet 5.6: a non-finite weight becomes 0, the byte
// R4's iFloor/clampr stores for it on x64 (int(NaN or inf) is INT_MIN).
// changed bit i marks a replaced weight, bit i + 4 a non-finite one.
inline bool preparePreviewWeights(float (&weights)[4], uint32_t influences,
    uint32_t& changed, const char*& error)
{
    changed = 0;
    if (influences < 1u || influences > 4u) {
        error = "skin_influences";
        return false;
    }
    for (uint32_t i = 0; i + 1u < influences; ++i) {
        uint32_t bits = 0;
        std::memcpy(&bits, &weights[i], sizeof(bits));
        if ((bits & 0x7f800000u) == 0x7f800000u) {
            weights[i] = 0.f;
            changed |= (1u << i) | (1u << (i + 4u));
            continue;
        }
        if (weights[i] < 0.f || weights[i] > 1.f) {
            weights[i] = weights[i] < 0.f ? 0.f : 1.f;
            changed |= 1u << i;
        }
    }
    return true;
}

// One portable vertex row from one source row. influences is the number of
// joint slots (1..4); explicitWeights holds the influences-1 stored source
// weights (2W: the weight of slot 1, 3W/4W: w[0..n-2]). Validates the source
// data and the reconstructed residual, never repairs it: a negative residual
// inside the frozen bound is kept bitwise. error names the failing rule and is
// never null on failure.
inline bool packVertex(
    const float position[3],
    const float normal[3],
    const uint16_t joints[4],
    const float explicitWeights[4],
    uint32_t influences,
    level_skin::Vertex& out,
    const char*& error)
{
    error = nullptr;
    out = level_skin::Vertex{};
    for (uint32_t i = 0; i < 3u; ++i)
    {
        if (!std::isfinite(position[i]))
        {
            error = "skin_position_not_finite";
            return false;
        }
        if (!std::isfinite(normal[i]))
        {
            error = "skin_normal_not_finite";
            return false;
        }
        out.position[i] = position[i];
    }
    if (influences < 1u || influences > 4u)
    {
        error = "skin_influences";
        return false;
    }

    float packedNormal[3] = {normal[0], normal[1], normal[2]};
    normalizeSafe(packedNormal);
    for (uint32_t i = 0; i < 3u; ++i)
    {
        out.normal[i] = decodeNormal(quantizeNormal(packedNormal[i]));
        if (!std::isfinite(out.normal[i]))
        {
            error = "skin_normal_not_finite";
            return false;
        }
    }

    if (influences == 1u)
    {
        out.joints[0] = joints[0];
        out.weights[0] = 1.f;
    }
    else
    {
        const uint32_t explicitCount = influences - 1u;
        for (uint32_t i = 0; i < explicitCount; ++i)
        {
            const float w = explicitWeights[i];
            if (!std::isfinite(w))
            {
                error = "skin_weight_not_finite";
                return false;
            }
            if (w < 0.f || w > 1.f)
            {
                error = "skin_weight_out_of_range";
                return false;
            }
        }

        if (influences == 2u)
        {
            // The one stored weight belongs to slot 1; slot 0 holds the
            // residual, exactly the shader's lerp(m0_0, m0_1, w).
            const float q = quantizeWeight(explicitWeights[0]);
            const float residual = 1.f - q;
            if (residual < -1.f / 255.f - 1e-5f || residual > 1.00001f)
            {
                error = "skin_residual_range";
                return false;
            }
            out.joints[0] = joints[0];
            out.weights[0] = residual;
            out.joints[1] = joints[1];
            out.weights[1] = q;
        }
        else
        {
            // 3W/4W: explicit quantized weights first, residual last, built by
            // the shader's sequential float32 subtraction 1 - w0 - w1 (- w2).
            float residual = 1.f;
            for (uint32_t i = 0; i < explicitCount; ++i)
            {
                const float q = quantizeWeight(explicitWeights[i]);
                out.joints[i] = joints[i];
                out.weights[i] = q;
                residual -= q;
            }
            if (residual < -1.f / 255.f - 1e-5f || residual > 1.00001f)
            {
                error = "skin_residual_range";
                return false;
            }
            out.joints[influences - 1u] = joints[influences - 1u];
            out.weights[influences - 1u] = residual;
        }
    }

    float sum = 0.f;
    for (uint32_t i = 0; i < 4u; ++i)
    {
        if (!std::isfinite(out.weights[i]))
        {
            error = "skin_weight_not_finite";
            return false;
        }
        sum += out.weights[i];
    }
    if (std::fabs(sum - 1.f) > 1e-5f)
    {
        error = "skin_weight_sum";
        return false;
    }
    return true;
}

// Refusals caused by a model's own weight data (M3, by Claude Sonnet 5.6).
// Such a model is left out and named; every other token stays fatal. The
// residual bound is a limit of this producer: the 2026-12-24 scan of the OGSR
// and GA meshes found no explicit sum above 1 beyond one byte step.
inline bool isWeightRefusal(const char* error)
{
    if (!error)
        return false;
    for (const char* token : {"skin_weight_not_finite", "skin_weight_out_of_range", "skin_weight_sum", "skin_residual_range"})
        if (std::strcmp(error, token) == 0)
            return true;
    return false;
}

// A source row as R4 draws it: finite explicit weights outside 0..1 are
// clamped as FSkinned.cpp clamps their bytes; non-finite ones are rejected.
inline bool packSourceVertex(const float position[3], const float normal[3], const uint16_t joints[4],
    float (&weights)[4], uint32_t influences, uint32_t& changed, level_skin::Vertex& out, const char*& error)
{
    return preparePreviewWeights(weights, influences, changed, error) &&
        packVertex(position, normal, joints, weights, influences, out, error);
}

} // namespace core

#ifndef LEVEL_SKIN_BRIDGE_CORE_ONLY

// One classified pass-0 dynamic candidate as the traversal sees it. The
// pointers address the visual's CPU replicas for the duration of the call and
// are never mapped GPU memory; replica retains the blocks themselves.
struct Candidate
{
    uint32_t object = 0;
    uint32_t lifetime = 0;
    const char* model = nullptr; // exact debug name bytes, NUL terminated
    uint32_t child = 0;
    uint32_t first = 0; // absolute index into the local index replica
    uint32_t count = 0;
    uint32_t vertices = 0;
    float world[16]{};
    uint32_t influences = 0;
    uint32_t boneCount = 0;
    uint32_t parentBones = 0;
    CKinematics* parent = nullptr;
    CSkeletonX::SSkinReplica replica;
};

// Real replica identity: the reference-counted shared-memory block pair (the
// interned storage, so two parts with the same source block share one mesh),
// the influence count and both replica sizes.
struct GeometryKey
{
    const void* vertexBlock = nullptr;
    const void* indexBlock = nullptr;
    uint32_t influences = 0;
    uint32_t rows = 0;
    uint32_t indexCount = 0;

    friend bool operator==(const GeometryKey&, const GeometryKey&) = default;
};

struct GeometryKeyHash
{
    size_t operator()(const GeometryKey& key) const
    {
        uint64_t state = 14695981039346656037ull;
        auto mix = [&state](uint64_t value) {
            for (int i = 0; i < 8; ++i)
            {
                state ^= (value >> (8 * i)) & 0xFFu;
                state *= 1099511628211ull;
            }
        };
        mix(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(key.vertexBlock)));
        mix(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(key.indexBlock)));
        mix(key.influences);
        mix(key.rows);
        mix(key.indexCount);
        return static_cast<size_t>(state);
    }
};

struct GeometryEntry
{
    std::shared_ptr<const level_skin::Mesh> geometry;
    uint64_t mesh = 0;
    uint32_t maxJoint = 0;  // highest referenced joint index + 1
    CSkeletonX::SSkinReplica hold; // owns vertexBlock/indexBlock for this entry
};

struct State
{
    bool parsed = false;
    bool enabled = false;
    bool failed = false;
    bool collecting = false;
    bool open = false;
    bool viewRequested = false; // this view began a skin harvest
    uint32_t generation = 0;
    uint32_t viewDev = 0;
    bool viewPip = false;
    uint32_t offered = 0;  // non-RM_SINGLE skeletons offered in this view
    uint32_t selected = 0; // draws actually built from them
    level_skin::History history;
    level_skin::Stream stream;
    std::unordered_map<GeometryKey, GeometryEntry, GeometryKeyHash> geometry;
};

inline State& state()
{
    static State s;
    return s;
}

inline void clearView(State& s)
{
    s.stream = level_skin::Stream{};
    s.offered = 0;
    s.selected = 0;
    s.viewDev = 0;
    s.viewPip = false;
    s.collecting = false;
    s.open = false;
    s.viewRequested = false;
}

inline void fail(const char* token)
{
    State& s = state();
    if (s.failed)
        return;
    s.failed = true;
    s.collecting = false;
    s.open = false;
    // A view that already began a harvest stays requested: its commit must
    // fail before dispatch instead of publishing a skinned-free view.
    s.stream = level_skin::Stream{};
    s.offered = 0;
    s.selected = 0;
    Msg("LEVELIVE error %s", token ? token : "unknown");
}

// Exact case-sensitive switch parse on the main thread, once. The skin request
// is only meaningful on top of the rigid pairing: without -level_rigid it
// fails loudly instead of falling back to a narrower mode. The rigid bridge
// parses and validates the rest of that pairing itself; its beginView gates
// every skin view, so an invalid rigid combination is already rejected loudly
// before a skin view can begin.
inline void initOnce()
{
    State& s = state();
    if (s.parsed)
        return;
    s.parsed = true;
    const level_recover::ParseGuard guard{s.failed};

    int argc = 0;
    LPWSTR* argv = r5_diag_gate::argv(&argc);
    if (!argv)
    {
        level_recover::latch().fatal();
        fail("command_line_parse_failed");
        return;
    }

    bool sawSkin = false;
    bool sawRigid = false;
    bool duplicate = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::wcscmp(argv[i], L"-level_skin") == 0)
        {
            if (sawSkin)
            {
                duplicate = true;
                break;
            }
            sawSkin = true;
        }
        else if (std::wcscmp(argv[i], L"-level_rigid") == 0)
        {
            sawRigid = true;
        }
    }
    LocalFree(argv);

    if (!sawSkin)
        return;
    if (duplicate)
    {
        fail("duplicate_level_skin_switch");
        return;
    }
    if (!sawRigid)
    {
        fail("level_skin_requires_level_rigid");
        return;
    }

    s.enabled = true;
}

inline bool active()
{
    if (!state().parsed)
        initOnce();
    const State& s = state();
    return s.enabled && !s.failed;
}

// Armed for the whole run: the switch was accepted, independent of a later
// failure.
inline bool enabled()
{
    if (!state().parsed)
        initOnce();
    return state().enabled;
}

inline bool failed()
{
    return state().failed;
}

// True from beginView until prepare, cancel or unload: this view must be
// prepared or its commit fails.
inline bool requested()
{
    return state().viewRequested;
}

// Called per pass-0 candidate of the immediate dynamic graph only; never
// parses the command line and never runs on a deferred worker.
inline bool collecting()
{
    const State& s = state();
    return s.collecting && !s.failed;
}

// Level replacement: one monotonic generation, no wrap, no continuity across
// the replacement, and no geometry reuse from the previous level.
// M4 1c: forget a recoverable failure (the live bridge decides when).
inline void recover()
{
    State& s = state();
    s.failed = false;
    clearView(s);
    s.history.clear();
}

inline void onLevelLoad()
{
    if (!enabled())
        return;
    State& s = state();
    if (s.open || s.viewRequested)
    {
        fail("skin_view_not_closed");
        return;
    }
    if (s.generation == UINT32_MAX)
    {
        fail("skin_generation_exhausted");
        return;
    }
    ++s.generation;
    clearView(s);
    s.geometry.clear();
    s.history.clear();
}

inline void onLevelUnload()
{
    State& s = state();
    clearView(s);
    s.geometry.clear();
    s.history.clear();
}

// Opens one view. Called from the rigid producer's beginView, so both streams
// of a view always start at the same point, before the dynamic graph is
// entered and before any candidate is harvested.
inline bool beginView(uint32_t dev, bool pip)
{
    if (!active())
        return false;
    State& s = state();
    if (s.open || s.viewRequested)
    {
        fail("duplicate_skin_view");
        return false;
    }
    if (s.generation == 0)
    {
        fail("invalid_generation");
        return false;
    }
    s.stream = level_skin::Stream{};
    s.stream.active = true;
    s.stream.generation = s.generation;
    s.offered = 0;
    s.selected = 0;
    s.viewDev = dev;
    s.viewPip = pip;
    s.open = true;
    s.collecting = true;
    s.viewRequested = true;
    return true;
}

// Real current palette: 3 consecutive float4 rows per bone in fill_array
// order (row 0 = M_11 M_21 M_31 M_41, row 1 = M_12 M_22 M_32 M_42, row 2 =
// M_13 M_23 M_33 M_43), read from the same LL_GetTransform_R the engine
// uploads. False on a non-finite row.
inline bool fillPalette(CKinematics* parent, uint32_t boneCount, std::vector<level_skin::Bone>& out)
{
    out.assign(boneCount, level_skin::Bone{});
    for (uint32_t mid = 0; mid < boneCount; ++mid)
    {
        const Fmatrix& M = parent->LL_GetTransform_R(static_cast<u16>(mid));
        float* rows = out[mid].rows;
        rows[0] = M._11;
        rows[1] = M._21;
        rows[2] = M._31;
        rows[3] = M._41;
        rows[4] = M._12;
        rows[5] = M._22;
        rows[6] = M._32;
        rows[7] = M._42;
        rows[8] = M._13;
        rows[9] = M._23;
        rows[10] = M._33;
        rows[11] = M._43;
        for (uint32_t i = 0; i < 12u; ++i)
        {
            if (!std::isfinite(rows[i]))
                return false;
        }
    }
    return true;
}

// Builds one portable row from the typed replica row. joints/weights keep the
// shader's slot order; 2W stores its single weight on slot 1.
inline bool packRow(const CSkeletonX::SSkinReplica& replica, uint32_t row, uint32_t influences, level_skin::Vertex& out, const char*& error,
    bool* nonFinite = nullptr)
{
    float position[3] = {0.f, 0.f, 0.f};
    float normal[3] = {0.f, 0.f, 0.f};
    uint16_t joints[4] = {0u, 0u, 0u, 0u};
    float weights[4] = {0.f, 0.f, 0.f, 0.f};
    switch (influences)
    {
    case 1u:
    {
        const vertBoned1W& src = static_cast<const vertBoned1W*>(replica.vertices)[row];
        position[0] = src.P.x;
        position[1] = src.P.y;
        position[2] = src.P.z;
        normal[0] = src.N.x;
        normal[1] = src.N.y;
        normal[2] = src.N.z;
        joints[0] = static_cast<uint16_t>(src.matrix);
        break;
    }
    case 2u:
    {
        const vertBoned2W& src = static_cast<const vertBoned2W*>(replica.vertices)[row];
        position[0] = src.P.x;
        position[1] = src.P.y;
        position[2] = src.P.z;
        normal[0] = src.N.x;
        normal[1] = src.N.y;
        normal[2] = src.N.z;
        joints[0] = src.matrix0;
        joints[1] = src.matrix1;
        weights[0] = src.w;
        break;
    }
    case 3u:
    {
        const vertBoned3W& src = static_cast<const vertBoned3W*>(replica.vertices)[row];
        position[0] = src.P.x;
        position[1] = src.P.y;
        position[2] = src.P.z;
        normal[0] = src.N.x;
        normal[1] = src.N.y;
        normal[2] = src.N.z;
        for (uint32_t i = 0; i < 3u; ++i)
            joints[i] = src.m[i];
        weights[0] = src.w[0];
        weights[1] = src.w[1];
        break;
    }
    default:
    {
        const vertBoned4W& src = static_cast<const vertBoned4W*>(replica.vertices)[row];
        position[0] = src.P.x;
        position[1] = src.P.y;
        position[2] = src.P.z;
        normal[0] = src.N.x;
        normal[1] = src.N.y;
        normal[2] = src.N.z;
        for (uint32_t i = 0; i < 4u; ++i)
            joints[i] = src.m[i];
        weights[0] = src.w[0];
        weights[1] = src.w[1];
        weights[2] = src.w[2];
        break;
    }
    }
    uint32_t changed = 0;
    const bool packed = core::packSourceVertex(position, normal, joints, weights, influences, changed, out, error);
    if (nonFinite && (changed >> 4u))
        *nonFinite = true;
    if (changed) {
        static uint32_t reports = 0;
        if (reports < 12u) {
            ++reports;
            Msg("N7SKINCLAMP %u row=%u influences=%u mask=%u", Device.dwFrame, row, influences, changed);
        }
    }
    return packed;
}

// A model drawn with R4's byte 0 for a non-finite weight, named once.
inline void reportNonFinite(const char* model)
{
    static std::mutex mutex;
    static std::set<std::string> logged;
    const std::lock_guard<std::mutex> lock(mutex);
    if (logged.insert(model ? model : "-").second)
        Msg("R5SKINNAN %u weight_not_finite stored=0 name=%s", Device.dwFrame, model ? model : "-");
}

// Resolves (or builds once) the immutable geometry of one replica in the one
// shared per-generation cache. On a miss every source row is validated and
// packed; on a hit the cached mesh is reused and only the O(1) joint bound of
// the draw remains. Never caches an invalid mesh and never reads a mutated
// replica after the first build: the entry owns its own immutable copy of the
// whole block. A rejected resolve reports its token through outError and
// mutates nothing; the caller owns the failure path, so the N6 M3 hands
// producer can share this cache without failing the world skin stream for a
// hands-only error.
inline const GeometryEntry* geometryForHands(const Candidate& c, const char*& outError)
{
    outError = nullptr;
    State& s = state();
    const GeometryKey key{c.replica.vertexBlock, c.replica.indexBlock, c.replica.influences, c.replica.rows, c.replica.indexCount};
    const auto found = s.geometry.find(key);
    if (found != s.geometry.end())
        return &found->second;
    if (s.geometry.size() >= kMaxGeometry)
    {
        outError = "skin_geometry_limit";
        return nullptr;
    }
    if (c.replica.influences != c.influences)
    {
        outError = "skin_replica_influence_mismatch";
        return nullptr;
    }
    if (!c.replica.vertices || !c.replica.index)
    {
        outError = "skin_replica_missing";
        return nullptr;
    }

    GeometryEntry entry;
    entry.hold = c.replica;
    auto mesh = std::make_shared<level_skin::Mesh>();
    mesh->influences = c.influences;
    mesh->vb.resize(c.replica.rows);
    mesh->ib.assign(c.replica.index, c.replica.index + c.replica.indexCount);

    uint32_t maxJoint = 0;
    const char* error = nullptr;
    bool nonFinite = false;
    for (uint32_t row = 0; row < c.replica.rows; ++row)
    {
        if (!packRow(c.replica, row, c.influences, mesh->vb[row], error, &nonFinite))
        {
            outError = error;
            return nullptr;
        }
        for (uint32_t i = 0; i < c.influences; ++i)
        {
            const uint32_t joint = static_cast<uint32_t>(mesh->vb[row].joints[i]);
            if (joint >= c.boneCount)
            {
                outError = "skin_joint_out_of_range";
                return nullptr;
            }
            if (joint + 1u > maxJoint)
                maxJoint = joint + 1u;
        }
    }

    if (nonFinite)
        reportNonFinite(c.model);
    entry.geometry = mesh;
    entry.mesh = level_skin::meshHash(*mesh);
    entry.maxJoint = maxJoint;
    const auto inserted = s.geometry.emplace(key, std::move(entry));
    return &inserted.first->second;
}

// True when the refused model is to be omitted; logs it once by name.
inline bool omitRefused(const char* model, const char* error)
{
    if (!core::isWeightRefusal(error))
        return false;
    static std::mutex mutex;
    static std::set<std::string> logged;
    const std::lock_guard<std::mutex> lock(mutex);
    if (logged.insert(std::string(model ? model : "-") + ' ' + error).second)
        Msg("R5OMIT %u skinned_model not_drawn reason=%s name=%s", Device.dwFrame, error, model ? model : "-");
    return true;
}

// World skin path: the shared resolve above, with a rejected resolve failing
// the view, except a weight refusal, which omits the model and takes back its
// offer.
inline const GeometryEntry* geometryFor(const Candidate& c)
{
    const char* error = nullptr;
    const GeometryEntry* entry = geometryForHands(c, error);
    if (!entry && error)
    {
        if (omitRefused(c.model, error) || level_recover::drop("skin", error))
            --state().offered;
        else
            fail(error);
    }
    return entry;
}

// One non-RM_SINGLE skeleton of the M1 selection. Every structural
// precondition is checked here so a malformed draw reports a specific token
// instead of only failing level_skin::validate later.
// A refusal before the candidate was counted.
inline void refuse(const char* token)
{
    if (!level_recover::drop("skin", token))
        fail(token);
}

inline void consider(Candidate c)
{
    State& s = state();
    if (!s.collecting || s.failed)
        return;
    if (s.offered == UINT32_MAX)
    {
        fail("skin_offer_overflow");
        return;
    }
    // Every non-RM_SINGLE skeleton of the M1 selection is offered exactly once
    // by the same traversal that counts it as rigid "multi"; prepare() proves
    // none of them was dropped.
    ++s.offered;
    // A refused candidate takes back its own count; the others stay.
    const auto refuseOne = [&s](const char* token) {
        if (level_recover::drop("skin", token))
            --s.offered;
        else
            fail(token);
    };
    if (!c.model || !*c.model)
    {
        refuseOne("skin_model_missing");
        return;
    }
    if (c.object >= 65535u)
    {
        refuseOne("skin_object_id");
        return;
    }
    if (c.lifetime == 0)
    {
        refuseOne("skin_object_lifetime");
        return;
    }
    if (c.child >= 65535u)
    {
        refuseOne("skin_child_id");
        return;
    }
    if (c.influences < 1u || c.influences > 4u)
    {
        refuseOne("skin_influences");
        return;
    }
    if (c.boneCount == 0u || c.boneCount > kMaxBones)
    {
        refuseOne("skin_bone_count");
        return;
    }
    if (c.boneCount > c.parentBones)
    {
        refuseOne("skin_bone_count_exceeds_parent");
        return;
    }
    if (!c.parent)
    {
        refuseOne("skin_parent_missing");
        return;
    }
    if (!c.replica.vertices || c.replica.rows == 0u || c.replica.rows > kMaxRows)
    {
        refuseOne("skin_vertex_replica_missing");
        return;
    }
    if (!c.replica.index || c.replica.indexCount < 3u)
    {
        refuseOne("skin_index_replica_missing");
        return;
    }
    if (c.vertices == 0u || c.vertices > c.replica.rows)
    {
        refuseOne("skin_vertex_range");
        return;
    }
    if (c.count == 0u || (c.count % 3u) != 0u)
    {
        refuseOne("skin_index_count");
        return;
    }
    if (static_cast<uint64_t>(c.first) + c.count > static_cast<uint64_t>(c.replica.indexCount))
    {
        refuseOne("skin_index_range");
        return;
    }
    for (int i = 0; i < 16; ++i)
    {
        if (!std::isfinite(c.world[i]))
        {
            refuseOne("skin_world_not_finite");
            return;
        }
    }
    // Strict runs keep failing at stream validation.
    if (!level_skin::detail::affineMatrix(c.world) && level_recover::drop("skin", "skin_world_not_affine"))
    {
        --s.offered;
        return;
    }
    level_peaks::note(level_peaks::List::skin, s.stream.draws.size() + 1, kMaxDraws);
    if (s.stream.draws.size() >= kMaxDraws)
    {
        refuseOne("skin_draw_limit");
        return;
    }

    const GeometryEntry* entry = geometryFor(c);
    if (!entry)
        return;
    if (entry->maxJoint > c.boneCount)
    {
        refuseOne("skin_joint_out_of_range");
        return;
    }

    std::vector<level_skin::Bone> palette;
    if (!fillPalette(c.parent, c.boneCount, palette))
    {
        refuseOne("skin_palette_not_finite");
        return;
    }

    level_skin::Draw draw{};
    draw.object = c.object;
    draw.lifetime = c.lifetime;
    draw.model = level_rigid::modelHash(c.model);
    if (draw.model == 0)
    {
        refuseOne("skin_model_hash");
        return;
    }
    draw.child = c.child;
    draw.mesh = entry->mesh;
    draw.first = c.first;
    draw.count = c.count;
    draw.vertices = c.vertices;
    std::memcpy(draw.world, c.world, sizeof(draw.world));
    // No accepted history yet: the no-history rule requires an identical
    // previous world and previous palette until History::resolve proves
    // continuity.
    std::memcpy(draw.previous, c.world, sizeof(draw.previous));
    draw.history = false;
    draw.geometry = entry->geometry;
    draw.palette = std::move(palette);
    draw.previousPalette = draw.palette;

    for (const level_skin::Draw& other : s.stream.draws)
    {
        if (other.object == draw.object && other.lifetime == draw.lifetime &&
            other.model == draw.model && other.child == draw.child)
        {
            fail("duplicate_skin_draw");
            return;
        }
    }

    s.stream.draws.push_back(std::move(draw));
    ++s.selected;
}

// Close the current view without publishing anything: drops the request too,
// so the next view starts clean. A producer failure keeps the request instead,
// see fail().
inline void cancel()
{
    clearView(state());
}

// Close the current view and install its stream in the view that is about to
// be dispatched. Continuity is resolved here, before anything is published; a
// rejected resolve publishes nothing and fails the commit.
inline bool prepare(level_view::View& view, uint32_t dev, bool pip)
{
    State& s = state();
    s.open = false;
    s.collecting = false;
    if (!s.viewRequested)
        return false;
    if (s.failed)
        return false;
    if (dev != s.viewDev || pip != s.viewPip)
    {
        fail("skin_view_mismatch");
        return false;
    }
    if (s.generation == 0)
    {
        fail("invalid_generation");
        return false;
    }

    // The skin stream is paired with the rigid stream of the same view. Every
    // non-RM_SINGLE skeleton the M1 traversal counts as rigid "multi" is
    // offered here exactly once, so selected == offered also proves no
    // offered candidate was dropped.
    level_skin::Stream& stream = s.stream;
    stream.active = true;
    stream.generation = s.generation;

    if (!level_skin::validate(stream))
    {
        fail("skin_validate_failed");
        return false;
    }
    if (!s.history.resolve(stream, pip, dev))
    {
        fail("skin_history_rejected");
        return false;
    }
    if (!level_skin::validate(stream))
    {
        fail("skin_history_validate_failed");
        return false;
    }
    if (static_cast<uint64_t>(s.selected) != static_cast<uint64_t>(stream.draws.size()))
    {
        fail("skin_selected_count_mismatch");
        return false;
    }
    if (s.selected != s.offered)
    {
        fail("skin_offered_count_mismatch");
        return false;
    }

    view.skin = std::move(stream);
    s.viewRequested = false;
    return true;
}

inline std::string formatLine(uint32_t dev, bool pip, uint32_t selected, uint32_t history, uint64_t digest, uint64_t keyDigest)
{
    std::string line = "LEVELSKIN ";
    level_live::appendU32(line, dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    level_live::appendU32(line, selected);
    line.push_back(' ');
    level_live::appendU32(line, history);
    line.push_back(' ');
    level_live::appendDigest(line, digest);
    line.push_back(' ');
    level_live::appendDigest(line, keyDigest);
    return line;
}

// One row per accepted view, directly after that view's LEVELRIGIDKEY row. The
// counts and the submitted stream come from prepare(); the counters are
// cleared here afterwards.
inline void logAccepted(uint32_t dev, bool pip, const level_skin::Stream& skin)
{
    State& s = state();
    if (s.failed)
        return;
    uint32_t history = 0;
    for (const level_skin::Draw& d : skin.draws)
    {
        if (d.history)
            ++history;
    }
    if (r5_diag_gate::frameLog())
        Msg("%s", formatLine(dev, pip, s.selected, history, level_skin::digest(skin), level_skin::keyDigest(skin)).c_str());
    s.stream = level_skin::Stream{};
    s.offered = 0;
    s.selected = 0;
}

#endif // LEVEL_SKIN_BRIDGE_CORE_ONLY

} // namespace level_skin_bridge
