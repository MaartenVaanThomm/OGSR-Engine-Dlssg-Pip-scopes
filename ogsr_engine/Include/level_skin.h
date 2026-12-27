#pragma once
// N6 M2 portable skinned draw stream (B). Self-contained (C++ standard
// library only): no D3D/DXGI/Vulkan/engine types appear here. level_view.h
// includes this header and appends one level_skin::Stream skin{} at the end
// of level_view::View, so the producer, both render adapters and the
// observer validate and hash the same words. Additive -level_skin exact
// opt-in on top of a valid -level_rigid pairing: no change to the prior
// mode, the SDR reference, gameplay or the existing static and rigid
// formats.
//
// Vertex is one 48-byte local-space row: position, normal, four uint16
// joints and four float weights (offsets 0, 12, 24, 32). Mesh is one shared
// immutable geometry (influences 1..4 plus whole vb/ib). Draw references
// that geometry through a shared_ptr<const Mesh> and carries the gameplay
// identity (object, lifetime, model, child), the mesh hash of the whole
// immutable vb/ib payload (never a hardware read), the selected triangle
// window (first/count/vertices), both row-major 16-float world matrices
// (world and previous) plus the history flag, and both palettes of 12-float
// bone rows (palette and previousPalette). Each bone row is 3 consecutive
// float4 rows exactly as fill_array uploads them (xyz dot input + w
// translation). Stream is one view's draw list for one level generation.
//
// Weight packing matches FSkinned.cpp exactly: influences is the number of
// slots per vertex (including zero weights), missing slots must be joint
// and weight zero, and the stored weights hold the quantized explicit
// inputs plus one residual. q(w) = float(floor(w * 255.f + .5f)) / 255.f;
// the residual is reconstructed in float32 by subtracting the explicit
// weights sequentially from 1. 1W = [1] (the single slot is the residual),
// 2W = [1-q(w), q(w)] (residual first), 3W and 4W = explicit q(w0..n-2)
// then the residual last. Quantization can make the residual slightly
// negative (the synthetic two-0.5-weights 3W case gives -1/255); that value
// is preserved as is - no repairs to a negative residual and no
// renormalizing.
//
// meshHash: FNV-1a 64 over the uint32 influences, vb size and ib size,
// then the whole 48-byte VB rows little endian (including the uint16
// joints), then the whole uint16 IB little endian. The exact model hash
// stays level_rigid::modelHash (the debug name bytes including any :part
// suffix, excluding NUL). No object pointers appear in any hash.
//
// validate(): strict structural rules, failing closed. Inactive requires
// generation 0 and no draws; active requires a nonzero generation and at
// most 4096 draws (an empty active view is valid). Per draw: object/child
// < 65535, lifetime > 0, model nonzero, mesh == meshHash of the referenced
// immutable geometry, 0 < vertices <= vb.size() <= 65536, count > 0 and a
// multiple of 3, widened first+count <= ib.size(), every selected index <
// vertices, finite vertex data (positions, normals, weights) and both
// matrices, affine row-major [3,7,11,15] = 0,0,0,1 on both matrices, a
// no-history draw keeps previous bitwise identical to world and
// previousPalette bitwise identical to palette, and no duplicate
// (object,lifetime,model,child) tuple in a view. Per mesh: influences 1..4,
// missing slots zero, weights finite and summing within 1e-5 of 1, the
// stored explicit weights in [0,1], the float32-reconstructed residual
// within [-1/255-1e-5, 1.00001], and every referenced joint index below
// the palette size. Palettes are 1..128 bones for this paired profile,
// both palette sizes equal and all bone rows finite. A published mesh is
// immutable: its hash and payload are checked once per mesh object, and each
// index window once per (mesh, first, count, vertices); see
// level_mesh_check.h. A mesh changed in place after that is NOT re-checked.
// Everything per draw is still checked on every call.
//
// History::resolve accepts an active stream with valid current data and
// overwrites history, previous and previousPalette per draw, independently
// per view (pip flag); their input values are never inspected. Only the
// last accepted consecutive DEVICE frame (no wrap) of the same level
// generation reuses the last world and palette as previous/previousPalette
// with history=true for an unchanged (object,lifetime,model,child,palette
// size,mesh) key - the M1 key with the bone replaced by the palette size.
// Every other draw resets bitwise (previous = world, previousPalette =
// palette, history = false), so an invisible draw means absent history on
// reappearance, independently per main/PiP. Gaps (a missing view included,
// PiP too), key changes and level replacement reset continuity. A
// non-increasing frame in the same generation/view and any generation
// regression are rejected, and a failure never mutates the stream or
// publishes new history. clear() drops all continuity on unload. Only
// key+world+palette metadata of the last accepted view is kept per view -
// never geometry or pointers.
//
// receipt(): per issued draw 47 + 24 * boneCount uint32 words in issue
// order without a file header - ordinal, object, lifetime, modelLo,
// modelHi, child, meshLo, meshHi, first, count, vertices, influences,
// boneCount, history (0/1), generation (15), world[16], previous[16] as
// float bits (47), then the current palette (boneCount*12) and the
// previous palette (boneCount*12); no other bytes. digest(): FNV-1a 64
// over all those words in issue order. keyDigest(): one FNV-1a 64 stream
// continued across the ordered draws over the per-draw key input -
// ordinal, object, lifetime, modelLo, modelHi, child, first, count,
// vertices, influences, boneCount (11), world[16] and the current palette
// (boneCount*12); the R4 actual key hashes that input independently. An
// empty active view hashes to the offset basis 0xcbf29ce484222325 and
// produces a zero-byte <view>.skin file from the producer; inactive views
// never write one. The .skin file is exactly these raw LE words without a
// header. The shader writes id 0xc0000000|ordinal; the older 0x80000000
// rigid and static ID spaces are unchanged.
// Author: MiMo-V2.6-Pro (Xiaomi, T3 Code)

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "level_mesh_check.h"

namespace level_skin {

struct Vertex { float position[3]{}, normal[3]{}; uint16_t joints[4]{}; float weights[4]{}; }; // 48 bytes, 0 12 24 32.
static_assert(sizeof(Vertex) == 48, "level_skin::Vertex must be 48 bytes");

struct Mesh { uint32_t influences=0; std::vector<Vertex> vb; std::vector<uint16_t> ib; }; // Shared immutable geometry.

struct Bone { float rows[12]{}; }; // 3 consecutive float4 rows, xyz dot input + w translation.
static_assert(sizeof(Bone) == 48, "level_skin::Bone must be 48 bytes");

struct Draw { uint32_t object=0, lifetime=0; uint64_t model=0; uint32_t child=0; uint64_t mesh=0; uint32_t first=0,count=0,vertices=0; bool history=false; float world[16]{}, previous[16]{}; std::shared_ptr<const Mesh> geometry; std::vector<Bone> palette, previousPalette; float eyecup[8][4]{}; };

struct Stream { bool active=false; uint32_t generation=0; std::vector<Draw> draws; };

namespace detail {

// FNV-1a 64 over explicit little-endian words; host-endianness independent.
inline constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
inline constexpr uint64_t kFnvPrime = 1099511628211ULL;
inline constexpr size_t kMaxDraws = 4096;
inline constexpr size_t kMaxVertices = 65536;
inline constexpr size_t kMaxBones = 128;

inline void fnvByte(uint64_t& state, uint8_t b) {
    state ^= static_cast<uint64_t>(b);
    state *= kFnvPrime;
}

inline void fnvU16(uint64_t& state, uint16_t v) {
    fnvByte(state, static_cast<uint8_t>(v & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 8) & 0xFFu));
}

inline void fnvU32(uint64_t& state, uint32_t v) {
    fnvByte(state, static_cast<uint8_t>(v & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 8) & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 16) & 0xFFu));
    fnvByte(state, static_cast<uint8_t>((v >> 24) & 0xFFu));
}

inline uint32_t floatBits(float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

inline void fnvFloat(uint64_t& state, float v) {
    fnvU32(state, floatBits(v));
}

// One whole 48-byte VB row: position, normal, uint16 joints, weights.
inline void fnvVertex(uint64_t& state, const Vertex& v) {
    for (uint32_t i = 0; i < 3u; ++i) fnvFloat(state, v.position[i]);
    for (uint32_t i = 0; i < 3u; ++i) fnvFloat(state, v.normal[i]);
    for (uint32_t i = 0; i < 4u; ++i) fnvU16(state, v.joints[i]);
    for (uint32_t i = 0; i < 4u; ++i) fnvFloat(state, v.weights[i]);
}

inline bool finiteMatrix(const float m[16]) {
    for (uint32_t i = 0; i < 16u; ++i) {
        if (!std::isfinite(m[i]))
            return false;
    }
    return true;
}

inline bool affineMatrix(const float m[16]) {
    return m[3] == 0.0f && m[7] == 0.0f && m[11] == 0.0f && m[15] == 1.0f;
}

inline bool sameBits(const float a[16], const float b[16]) {
    return std::memcmp(a, b, 16 * sizeof(float)) == 0;
}

inline bool finiteBone(const Bone& b) {
    for (uint32_t i = 0; i < 12u; ++i) {
        if (!std::isfinite(b.rows[i]))
            return false;
    }
    return true;
}

// Bitwise palette equality (memcmp semantics: -0.0f differs from 0.0f).
inline bool samePaletteBits(const std::vector<Bone>& a, const std::vector<Bone>& b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::memcmp(&a[i], &b[i], sizeof(Bone)) != 0)
            return false;
    }
    return true;
}

} // namespace detail

inline uint64_t meshHash(const Mesh& m) {
    uint64_t state = detail::kFnvOffsetBasis;
    // Influences and the whole vb/ib sizes first, then every whole 48-byte
    // VB row (position, normal, uint16 joints, weights) and every uint16
    // index as explicit little-endian words, no padding, even beyond the
    // selected window.
    detail::fnvU32(state, m.influences);
    detail::fnvU32(state, static_cast<uint32_t>(m.vb.size()));
    detail::fnvU32(state, static_cast<uint32_t>(m.ib.size()));
    for (const Vertex& v : m.vb) detail::fnvVertex(state, v);
    for (uint16_t index : m.ib) detail::fnvU16(state, index);
    return state;
}

namespace detail {

// FSkinned.cpp residual slot: 1W keeps its single slot as the residual, 2W
// stores the residual first (slot 0), 3W/4W store the explicit q(w) slots
// then the residual last.
inline uint32_t residualSlot(uint32_t influences) {
    return influences <= 2u ? 0u : influences - 1u;
}

// Per-vertex rules of one immutable mesh. maxJoint accumulates the largest
// referenced joint index of the used slots for the per-draw palette check.
inline bool validVertex(const Vertex& v, uint32_t influences, uint32_t& maxJoint) {
    for (uint32_t i = 0; i < 3u; ++i) {
        if (!std::isfinite(v.position[i]) || !std::isfinite(v.normal[i]))
            return false;
    }
    float sum = 0.0f;
    for (uint32_t i = 0; i < 4u; ++i) {
        if (!std::isfinite(v.weights[i]))
            return false;
        sum += v.weights[i];
    }
    // Missing slots (beyond influences) carry joint and weight zero.
    for (uint32_t i = influences; i < 4u; ++i) {
        if (v.joints[i] != 0u || v.weights[i] != 0.0f)
            return false;
    }
    // Stored explicit input weights stay in [0,1] and the residual,
    // reconstructed in float32 by subtracting them sequentially from 1,
    // stays within the quantization range [-1/255-1e-5, 1.00001]. Nothing
    // is clamped and nothing is renormalized: a slightly negative residual
    // is preserved like skin.h, a residual outside that range fails closed.
    const uint32_t residual = residualSlot(influences);
    float computed = 1.0f;
    for (uint32_t i = 0; i < influences; ++i) {
        if (i == residual)
            continue;
        const float w = v.weights[i];
        if (!(w >= 0.0f && w <= 1.0f))
            return false;
        computed -= w;
    }
    if (!(computed >= -1.0f / 255.0f - 1e-5f && computed <= 1.00001f))
        return false;
    if (!(sum >= 1.0f - 1e-5f && sum <= 1.0f + 1e-5f))
        return false;
    for (uint32_t i = 0; i < influences; ++i) {
        if (v.joints[i] > maxJoint)
            maxJoint = v.joints[i];
    }
    return true;
}

// One amortized pass over an immutable mesh: the whole-payload hash and the
// per-vertex rules, plus the largest referenced joint index for the
// per-draw palette bound.
struct MeshCheck { uint64_t hash = 0; bool valid = false; uint32_t maxJoint = 0; };

inline MeshCheck checkMesh(const Mesh& m);

inline level_mesh_check::Cache<Mesh, MeshCheck>& meshCache() {
    static level_mesh_check::Cache<Mesh, MeshCheck> cache;
    return cache;
}

inline MeshCheck checkMesh(const Mesh& m) {
    MeshCheck c;
    c.hash = level_skin::meshHash(m);
    c.valid = true;
    if (m.influences < 1u || m.influences > 4u ||
        m.vb.empty() || m.vb.size() > kMaxVertices) {
        c.valid = false;
        return c;
    }
    for (const Vertex& v : m.vb) {
        if (!validVertex(v, m.influences, c.maxJoint)) {
            c.valid = false;
            return c;
        }
    }
    return c;
}

// Per-draw structural rules. The previous-side rules (previous matrix
// finite/affine/bitwise identity with world and previousPalette bitwise
// identity with palette when history is false, plus both palette sizes
// equal) only apply when checkPreviousRules is set: History::resolve
// overwrites history, previous and previousPalette, so its current-data
// check never looks at their input values. The referenced geometry must be
// non-null; the caller resolves the shared mesh check.
inline bool validDraw(const Draw& d, bool checkPreviousRules, const MeshCheck& g) {
    if (d.object >= 65535u || d.child >= 65535u)
        return false;
    if (d.lifetime == 0u)
        return false;
    if (d.model == 0ull)
        return false;
    if (!g.valid || d.mesh != g.hash)
        return false;
    const Mesh& geometry = *d.geometry;
    if (d.vertices == 0u ||
        static_cast<uint64_t>(d.vertices) > static_cast<uint64_t>(geometry.vb.size()))
        return false;
    if (d.count == 0u || (d.count % 3u) != 0u)
        return false;
    if (static_cast<uint64_t>(d.first) + static_cast<uint64_t>(d.count) >
        static_cast<uint64_t>(geometry.ib.size()))
        return false;
    if (!meshCache().indicesBelow(d.geometry, d.first, d.count, d.vertices))
        return false;
    if (!finiteMatrix(d.world) || !affineMatrix(d.world))
        return false;
    // Palettes: 1..128 bones for this paired profile, every bone row finite
    // and every referenced joint index strictly below the palette size.
    const size_t bones = d.palette.size();
    if (bones == 0u || bones > kMaxBones)
        return false;
    if (g.maxJoint >= bones)
        return false;
    for (const Bone& b : d.palette) {
        if (!finiteBone(b))
            return false;
    }
    if (checkPreviousRules) {
        if (d.previousPalette.size() != bones)
            return false;
        for (const Bone& b : d.previousPalette) {
            if (!finiteBone(b))
                return false;
        }
        if (!finiteMatrix(d.previous) || !affineMatrix(d.previous))
            return false;
        if (!d.history && (!sameBits(d.previous, d.world) || !samePaletteBits(d.previousPalette, d.palette)))
            return false;
    }
    return true;
}

inline bool validateImpl(const Stream& s, bool checkPreviousRules) {
    if (!s.active)
        return s.generation == 0u && s.draws.empty();
    if (s.generation == 0u)
        return false;
    if (s.draws.size() > kMaxDraws)
        return false;
    // The costly whole-mesh hash and payload checks run once per published
    // mesh object (level_mesh_check.h). This per-pass map only avoids taking
    // that cache's lock for every draw, and keeps the forced full check at
    // once per mesh per pass, as before.
    std::unordered_map<const Mesh*, MeshCheck> checked;
    for (const Draw& d : s.draws) {
        const Mesh* geometry = d.geometry.get();
        if (geometry == nullptr)
            return false;
        auto it = checked.find(geometry);
        if (it == checked.end())
            it = checked.emplace(geometry, meshCache().result(d.geometry, checkMesh)).first;
        if (!validDraw(d, checkPreviousRules, it->second))
            return false;
    }
    // No duplicate (object,lifetime,model,child) tuple in the view.
    if (s.draws.size() > 1u) {
        std::vector<const Draw*> byKey;
        byKey.reserve(s.draws.size());
        for (const Draw& d : s.draws) byKey.push_back(&d);
        std::sort(byKey.begin(), byKey.end(), [](const Draw* a, const Draw* b) {
            if (a->object != b->object) return a->object < b->object;
            if (a->lifetime != b->lifetime) return a->lifetime < b->lifetime;
            if (a->model != b->model) return a->model < b->model;
            return a->child < b->child;
        });
        for (size_t i = 1; i < byKey.size(); ++i) {
            const Draw* a = byKey[i - 1];
            const Draw* b = byKey[i];
            if (a->object == b->object && a->lifetime == b->lifetime &&
                a->model == b->model && a->child == b->child)
                return false;
        }
    }
    return true;
}

} // namespace detail

inline bool validate(const Stream& s) {
    return detail::validateImpl(s, true);
}

inline std::vector<uint32_t> receipt(const Stream& s) {
    std::vector<uint32_t> words;
    size_t total = 0;
    for (const Draw& d : s.draws)
        total += 47u + 24u * d.palette.size();
    words.reserve(total);
    uint32_t ordinal = 0;
    for (const Draw& d : s.draws) {
        const uint32_t influences = d.geometry ? d.geometry->influences : 0u;
        const uint32_t boneCount = static_cast<uint32_t>(d.palette.size());
        words.push_back(ordinal);
        words.push_back(d.object);
        words.push_back(d.lifetime);
        words.push_back(static_cast<uint32_t>(d.model & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(d.model >> 32));
        words.push_back(d.child);
        words.push_back(static_cast<uint32_t>(d.mesh & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(d.mesh >> 32));
        words.push_back(d.first);
        words.push_back(d.count);
        words.push_back(d.vertices);
        words.push_back(influences);
        words.push_back(boneCount);
        words.push_back(d.history ? 1u : 0u);
        words.push_back(s.generation);
        for (uint32_t i = 0; i < 16u; ++i) words.push_back(detail::floatBits(d.world[i]));
        for (uint32_t i = 0; i < 16u; ++i) words.push_back(detail::floatBits(d.previous[i]));
        for (uint32_t i = 0; i < boneCount; ++i)
            for (uint32_t r = 0; r < 12u; ++r)
                words.push_back(detail::floatBits(d.palette[i].rows[r]));
        // Receipts come from validated streams where both palettes have
        // exactly boneCount rows; a shorter previousPalette still emits its
        // exact boneCount*12 words (zero-filled) instead of reading out of
        // bounds, and no other bytes.
        for (uint32_t i = 0; i < boneCount; ++i) {
            const Bone* b = (i < d.previousPalette.size()) ? &d.previousPalette[i] : nullptr;
            for (uint32_t r = 0; r < 12u; ++r)
                words.push_back(b != nullptr ? detail::floatBits(b->rows[r]) : 0u);
        }
        ++ordinal;
    }
    return words;
}

inline uint64_t digest(const Stream& s) {
    uint64_t state = detail::kFnvOffsetBasis;
    for (uint32_t word : receipt(s))
        detail::fnvU32(state, word);
    return state;
}

inline uint64_t keyDigest(const Stream& s) {
    uint64_t state = detail::kFnvOffsetBasis;
    uint32_t ordinal = 0;
    for (const Draw& d : s.draws) {
        const uint32_t influences = d.geometry ? d.geometry->influences : 0u;
        const uint32_t boneCount = static_cast<uint32_t>(d.palette.size());
        detail::fnvU32(state, ordinal);
        detail::fnvU32(state, d.object);
        detail::fnvU32(state, d.lifetime);
        detail::fnvU32(state, static_cast<uint32_t>(d.model & 0xFFFFFFFFull));
        detail::fnvU32(state, static_cast<uint32_t>(d.model >> 32));
        detail::fnvU32(state, d.child);
        detail::fnvU32(state, d.first);
        detail::fnvU32(state, d.count);
        detail::fnvU32(state, d.vertices);
        detail::fnvU32(state, influences);
        detail::fnvU32(state, boneCount);
        for (uint32_t i = 0; i < 16u; ++i)
            detail::fnvFloat(state, d.world[i]);
        for (uint32_t i = 0; i < boneCount; ++i)
            for (uint32_t r = 0; r < 12u; ++r)
                detail::fnvFloat(state, d.palette[i].rows[r]);
        ++ordinal;
    }
    return state;
}

class History {
public:
    bool resolve(Stream& s, bool pip, uint32_t frame);
    void clear();

private:
    // Per-view continuity metadata: key + world + palette of the last
    // accepted view only, never geometry or pointers. The key is the M1
    // (object,lifetime,model,child,bone,mesh) key with the bone replaced by
    // the palette size.
    struct Key { uint32_t object=0, lifetime=0; uint64_t model=0; uint32_t child=0, boneCount=0; uint64_t mesh=0; };
    struct Entry { Key key; float world[16]{}; std::vector<Bone> palette; };
    struct Slot { bool accepted=false; uint32_t generation=0, frame=0; std::vector<Entry> last; };

    static bool keyLess(const Key& a, const Key& b) {
        if (a.object != b.object) return a.object < b.object;
        if (a.lifetime != b.lifetime) return a.lifetime < b.lifetime;
        if (a.model != b.model) return a.model < b.model;
        if (a.child != b.child) return a.child < b.child;
        if (a.boneCount != b.boneCount) return a.boneCount < b.boneCount;
        return a.mesh < b.mesh;
    }
    static bool keyEqual(const Key& a, const Key& b) {
        return a.object == b.object && a.lifetime == b.lifetime && a.model == b.model &&
               a.child == b.child && a.boneCount == b.boneCount && a.mesh == b.mesh;
    }

    Slot slots_[2];
};

inline bool History::resolve(Stream& s, bool pip, uint32_t frame) {
    if (!s.active)
        return false;
    // Valid current data only; history, previous and previousPalette are
    // outputs of this call.
    if (!detail::validateImpl(s, false))
        return false;
    Slot& slot = slots_[pip ? 1 : 0];
    if (slot.accepted) {
        if (s.generation < slot.generation)
            return false; // generation regression
        if (s.generation == slot.generation && frame <= slot.frame)
            return false; // non-increasing DEVICE frame in this generation/view
    }
    // Consecutive DEVICE frames only, never wrapping.
    const bool continuous = slot.accepted &&
        s.generation == slot.generation &&
        static_cast<uint64_t>(frame) == static_cast<uint64_t>(slot.frame) + 1ull;

    // New per-view metadata from the current draws: key + world + palette only.
    std::vector<Entry> next;
    next.reserve(s.draws.size());
    for (const Draw& d : s.draws) {
        Entry e;
        e.key = Key{ d.object, d.lifetime, d.model, d.child,
                     static_cast<uint32_t>(d.palette.size()), d.mesh };
        std::memcpy(e.world, d.world, sizeof(e.world));
        e.palette = d.palette;
        next.push_back(std::move(e));
    }

    // Overwrite history, previous and previousPalette per draw: only an
    // unchanged key from the immediately preceding accepted view reuses its
    // world and palette as previous/previousPalette with history=true; every
    // other draw resets bitwise (previous = world, previousPalette = palette,
    // history = false).
    for (Draw& d : s.draws) {
        const Key key{ d.object, d.lifetime, d.model, d.child,
                       static_cast<uint32_t>(d.palette.size()), d.mesh };
        const Entry* found = nullptr;
        if (continuous) {
            const auto it = std::lower_bound(slot.last.begin(), slot.last.end(), key,
                [](const Entry& e, const Key& k) { return keyLess(e.key, k); });
            if (it != slot.last.end() && keyEqual(it->key, key))
                found = &*it;
        }
        if (found != nullptr) {
            std::memcpy(d.previous, found->world, sizeof(d.previous));
            d.previousPalette = found->palette;
            d.history = true;
        } else {
            std::memcpy(d.previous, d.world, sizeof(d.previous));
            d.previousPalette = d.palette;
            d.history = false;
        }
    }

    // Publish only now: every earlier failure left both stream and state
    // untouched ("failure must not publish new history").
    std::sort(next.begin(), next.end(),
        [](const Entry& a, const Entry& b) { return keyLess(a.key, b.key); });
    slot.last.swap(next);
    slot.accepted = true;
    slot.generation = s.generation;
    slot.frame = frame;
    return true;
}

inline void History::clear() {
    for (Slot& slot : slots_)
        slot = Slot{};
}

} // namespace level_skin
