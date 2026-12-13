#pragma once
// N6 M1 portable rigid draw stream (B). Self-contained (C++ standard library
// only): no D3D/DXGI/Vulkan/engine types appear here. level_view.h includes
// this header and appends one level_rigid::Stream rigid{} at the end of
// level_view::View, so the producer, both render adapters and the observer
// validate and hash the same words.
//
// Vertex is one 24-byte local-space row (position then normal). Draw carries
// the gameplay identity (object, lifetime, model, child, bone), the mesh hash
// of its whole local-space vb/ib (never a hardware read), the selected
// triangle window (first/count/vertices) and both row-major 16-float world
// matrices (world and previous) plus the history flag. Stream is one view's
// draw list for one level generation.
//
// meshHash: FNV-1a 64 over the concatenated whole 24-byte VB rows little
// endian then the whole uint16 IB little endian, no padding, even beyond the
// selected window. modelHash: FNV-1a 64 over the exact debug name bytes
// including any :part suffix, excluding the NUL terminator, no casing
// changes; null or empty returns 0.
//
// validate(): strict structural rules, failing closed. Inactive requires
// generation 0 and no draws; active requires a nonzero generation and at most
// 4096 draws (an empty active view is valid). Per draw: object/child/bone
// < 65535, lifetime > 0, model nonzero, mesh == meshHash, 0 < vertices <=
// vb.size() <= 65536, count > 0 and a multiple of 3, widened first+count <=
// ib.size(), every selected index < vertices, finite vertex data and both
// matrices, affine row-major [3,7,11,15] = 0,0,0,1 on both matrices, and a
// no-history draw keeps previous bitwise identical to world. No duplicate
// (object,lifetime,model,child) tuple in a view. No static or global state.
//
// History::resolve accepts an active stream with valid current data and
// overwrites history and previous per draw, independently per view (pip
// flag). Only the last accepted consecutive DEVICE frame (no wrap) of the
// same level generation reuses the last world as previous with history=true
// for an unchanged (object,lifetime,model,child,bone,mesh) key; every other
// draw gets previous=world bitwise and history=false. Gaps (a missing view
// included, PiP too), key changes and level replacement reset continuity.
// A non-increasing frame in the same generation/view and any generation
// regression are rejected, and a failure never publishes new history. clear()
// drops all continuity on unload. Only key+world metadata of the last view is
// kept per view - never geometry or pointers.
//
// receipt(): 46 uint32 words per draw in dense 0-based order - ordinal,
// object, lifetime, modelLo, modelHi, child, bone, meshLo, meshHi, first,
// count, vertices, history (0/1), generation, world[16], previous[16] as
// float bits. digest(): FNV-1a 64 over those receipt words serialized little
// endian; an empty receipt hashes to the offset basis 0xcbf29ce484222325.
// The sampled-view file <view>.rigid is exactly these raw LE words without a
// header, written by the producer for sampled active views even when empty;
// prior .issued/.trees and LEVELIVE formats are unchanged.
// Author: MiMo-V2.6-Pro (Xiaomi, T3 Code)

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace level_rigid {

struct Vertex { float position[3]{}; float normal[3]{}; }; // 24 bytes, local space.
static_assert(sizeof(Vertex) == 24, "level_rigid::Vertex must be 24 bytes");

struct Draw { uint32_t object=0, lifetime=0; uint64_t model=0; uint32_t child=0, bone=0; uint64_t mesh=0; uint32_t first=0, count=0, vertices=0; bool history=false; float world[16]{}, previous[16]{}; std::vector<Vertex> vb; std::vector<uint16_t> ib; };

struct Stream { bool active=false; uint32_t generation=0; std::vector<Draw> draws; };

namespace detail {

// FNV-1a 64 over explicit little-endian words; host-endianness independent.
inline constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
inline constexpr uint64_t kFnvPrime = 1099511628211ULL;
inline constexpr size_t kMaxDraws = 4096;
inline constexpr size_t kMaxVertices = 65536;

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

} // namespace detail

inline uint64_t meshHash(const Draw& d) {
    uint64_t state = detail::kFnvOffsetBasis;
    // Whole 24-byte VB rows, position then normal, even beyond the window.
    for (const Vertex& v : d.vb) {
        for (uint32_t i = 0; i < 3u; ++i) detail::fnvFloat(state, v.position[i]);
        for (uint32_t i = 0; i < 3u; ++i) detail::fnvFloat(state, v.normal[i]);
    }
    // Whole uint16 IB little endian, even beyond the selected window.
    for (uint16_t index : d.ib) detail::fnvU16(state, index);
    return state;
}

inline uint64_t modelHash(const char* name) {
    if (name == nullptr || name[0] == '\0')
        return 0;
    uint64_t state = detail::kFnvOffsetBasis;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(name); *p != 0; ++p)
        detail::fnvByte(state, *p);
    return state;
}

namespace detail {

// Per-draw structural rules. The previous-matrix rules (finite, affine,
// bitwise identity with world when history is false) only apply when
// checkPreviousRules is set: History::resolve overwrites history and previous,
// so its current-data check never looks at their input values.
inline bool validDraw(const Draw& d, bool checkPreviousRules) {
    if (d.object >= 65535u || d.child >= 65535u || d.bone >= 65535u)
        return false;
    if (d.lifetime == 0u)
        return false;
    if (d.model == 0ull)
        return false;
    if (d.mesh != level_rigid::meshHash(d))
        return false;
    if (d.vertices == 0u || d.vb.size() > kMaxVertices ||
        static_cast<uint64_t>(d.vertices) > static_cast<uint64_t>(d.vb.size()))
        return false;
    if (d.count == 0u || (d.count % 3u) != 0u)
        return false;
    if (static_cast<uint64_t>(d.first) + static_cast<uint64_t>(d.count) >
        static_cast<uint64_t>(d.ib.size()))
        return false;
    for (uint32_t i = 0; i < d.count; ++i) {
        if (static_cast<uint32_t>(d.ib[static_cast<size_t>(d.first) + i]) >= d.vertices)
            return false;
    }
    for (const Vertex& v : d.vb) {
        for (uint32_t i = 0; i < 3u; ++i) {
            if (!std::isfinite(v.position[i]) || !std::isfinite(v.normal[i]))
                return false;
        }
    }
    if (!finiteMatrix(d.world) || !affineMatrix(d.world))
        return false;
    if (checkPreviousRules) {
        if (!finiteMatrix(d.previous) || !affineMatrix(d.previous))
            return false;
        if (!d.history && !sameBits(d.previous, d.world))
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
    for (const Draw& d : s.draws) {
        if (!validDraw(d, checkPreviousRules))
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

class History {
public:
    bool resolve(Stream& s, bool pip, uint32_t frame);
    void clear();

private:
    // Per-view continuity metadata: key + world of the last accepted view
    // only, never geometry or pointers.
    struct Key { uint32_t object=0, lifetime=0; uint64_t model=0; uint32_t child=0, bone=0; uint64_t mesh=0; };
    struct Entry { Key key; float world[16]{}; };
    struct Slot { bool accepted=false; uint32_t generation=0, frame=0; std::vector<Entry> last; };

    static bool keyLess(const Key& a, const Key& b) {
        if (a.object != b.object) return a.object < b.object;
        if (a.lifetime != b.lifetime) return a.lifetime < b.lifetime;
        if (a.model != b.model) return a.model < b.model;
        if (a.child != b.child) return a.child < b.child;
        if (a.bone != b.bone) return a.bone < b.bone;
        return a.mesh < b.mesh;
    }
    static bool keyEqual(const Key& a, const Key& b) {
        return a.object == b.object && a.lifetime == b.lifetime && a.model == b.model &&
               a.child == b.child && a.bone == b.bone && a.mesh == b.mesh;
    }

    Slot slots_[2];
};

inline bool History::resolve(Stream& s, bool pip, uint32_t frame) {
    if (!s.active)
        return false;
    // Valid current data only; history and previous are outputs of this call.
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

    // New per-view metadata from the current draws: key + world only.
    std::vector<Entry> next;
    next.reserve(s.draws.size());
    for (const Draw& d : s.draws) {
        Entry e;
        e.key = Key{ d.object, d.lifetime, d.model, d.child, d.bone, d.mesh };
        std::memcpy(e.world, d.world, sizeof(e.world));
        next.push_back(e);
    }

    // Overwrite history and previous per draw: only an unchanged key from the
    // immediately preceding accepted view reuses its world as previous; every
    // other draw resets bitwise (previous = world, history = false).
    for (Draw& d : s.draws) {
        const Key key{ d.object, d.lifetime, d.model, d.child, d.bone, d.mesh };
        const Entry* found = nullptr;
        if (continuous) {
            const auto it = std::lower_bound(slot.last.begin(), slot.last.end(), key,
                [](const Entry& e, const Key& k) { return keyLess(e.key, k); });
            if (it != slot.last.end() && keyEqual(it->key, key))
                found = &*it;
        }
        if (found != nullptr) {
            std::memcpy(d.previous, found->world, sizeof(d.previous));
            d.history = true;
        } else {
            std::memcpy(d.previous, d.world, sizeof(d.previous));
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

inline std::vector<uint32_t> receipt(const Stream& s) {
    std::vector<uint32_t> words;
    words.reserve(s.draws.size() * 46u);
    uint32_t ordinal = 0;
    for (const Draw& d : s.draws) {
        words.push_back(ordinal);
        words.push_back(d.object);
        words.push_back(d.lifetime);
        words.push_back(static_cast<uint32_t>(d.model & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(d.model >> 32));
        words.push_back(d.child);
        words.push_back(d.bone);
        words.push_back(static_cast<uint32_t>(d.mesh & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(d.mesh >> 32));
        words.push_back(d.first);
        words.push_back(d.count);
        words.push_back(d.vertices);
        words.push_back(d.history ? 1u : 0u);
        words.push_back(s.generation);
        for (uint32_t i = 0; i < 16u; ++i) words.push_back(detail::floatBits(d.world[i]));
        for (uint32_t i = 0; i < 16u; ++i) words.push_back(detail::floatBits(d.previous[i]));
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

} // namespace level_rigid
