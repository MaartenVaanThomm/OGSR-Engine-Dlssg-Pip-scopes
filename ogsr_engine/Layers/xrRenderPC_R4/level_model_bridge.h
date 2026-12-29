#pragma once

#include "../../Include/level_peaks.h"
// N7 M1 deferred-only animated model producer (D). R4 side. Included from R4
// translation units after stdafx.h / r4.h (level_live_bridge.h,
// r__dsgraph_render.cpp); it includes only the std-only model headers plus
// level_model_images.h, so it introduces no SkeletonX dependence and no
// circular includes: the SkeletonX-dependent gather lives in
// level_model_harvest.h, included only by r__dsgraph_render.cpp.
//
// State is one scratch level_model_surface::Stream per view plus the resident
// immutable geometry cache. The scratch resets at view start, on every failed
// commit and at level unload; the caches (geometry entries with their retained
// replica pins, and the G image cache) survive across views of one level and
// are dropped only on level load/unload and terminal poison, never silently
// recovered. Only a real deferred view (view.deferred, after the lighting
// prepare) moves the scratch into View::modelSurface, and only when all three
// scratch streams size-match the view's rigid/skin/hands streams exactly;
// sampled deferred views then log one LEVELMODEL row per draw in rigid, skin,
// hands order, right after their LEVELBRDF row, followed by one
// LEVELMODELCUT row per Mode::Aref binding with the live
// ps_r_alphatest_threshold word and one LEVELMODELPN row per PN
// (BumpPN/DetailPN/HudPN) binding with the harvest lod, the derived hardware
// tessellation factor and the 16 row-major projection words. Without the
// deferred arm (level_lighting_bridge::active() && state().deferred) nothing
// in this file runs: the harvest call sites return before touching it.
// Producer bridge by Muse Spark (Meta, T3 Code); alpha-cut rows and PN rows
// by GLM 5.3 Flash (Z.ai, T3 Code).

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../Include/level_model_surface.h"
#include "../../Include/level_model_assets.h"
#include "level_model_images.h"

namespace level_model_bridge {

using level_model_surface::Geometry;
using level_model_surface::Image;
using level_model_surface::Stream;
using level_model_surface::Vertex;

// Per-view draw cap, one binding per accepted animated draw. The rigid/skin
// producers fail their own views past their own limits first, so this only
// guards a divergence between the streams.
constexpr uint32_t kMaxDraws = 4096u;

// Real replica identity: the reference-counted shared-memory source block the
// part was loaded from, the influence count (1 for the single-bone rigid
// replica, 1..4 for the skin replicas) and the full replica row count. Index
// data is deliberately not part of the key: the cached Geometry is built from
// the full original replica rows only, never from a PM window. The naked
// address is never used: the entry keeps the caller's replica pin alive, so a
// freed block can never collide with a later unrelated allocation.
struct GeometryKey {
    const void* vertexBlock = nullptr;
    uint32_t influences = 0;
    uint32_t rows = 0;

    friend bool operator==(const GeometryKey&, const GeometryKey&) = default;
};

struct GeometryKeyHash {
    size_t operator()(const GeometryKey& key) const {
        uint64_t state = 14695981039346656037ull;
        auto mix = [&state](uint64_t value) {
            for (int i = 0; i < 8; ++i) {
                state ^= (value >> (8 * i)) & 0xFFu;
                state *= 1099511628211ull;
            }
        };
        mix(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(key.vertexBlock)));
        mix(key.influences);
        mix(key.rows);
        return static_cast<size_t>(state);
    }
};

struct GeometryEntry {
    std::shared_ptr<const Geometry> geometry;
    // Opaque replica pin built by the harvest side (holds the ref_smem /
    // SSkinReplica that owns vertexBlock). Never inspected here.
    std::shared_ptr<const void> pin;
};

struct State {
    Stream scratch;
    std::unordered_map<GeometryKey, GeometryEntry, GeometryKeyHash> geometry;
    uint64_t geometryBytes = 0;
};

inline State& state() {
    static State s;
    return s;
}

inline Stream& scratch() {
    return state().scratch;
}

// View-boundary reset: drops the scratch, keeps the resident caches.
inline void resetView() {
    state().scratch = Stream{};
}

// Load/unload/poison reset: drops the scratch, every cached geometry with its
// retained replica pin, the byte accounting and the shared image cache, so a
// failed or replaced level never leaves stale state behind.
inline void clearCaches() {
    State& s = state();
    s.scratch = Stream{};
    s.geometry.clear();
    s.geometryBytes = 0;
    level_model_images::clear();
}

inline bool considerRigid(level_model_surface::Binding&& binding) {
    State& s = state();
    level_peaks::note(level_peaks::List::surface_rigid, s.scratch.rigid.size() + 1, kMaxDraws);
    if (s.scratch.rigid.size() >= kMaxDraws)
        return false;
    s.scratch.rigid.push_back(std::move(binding));
    return true;
}

inline bool considerSkin(level_model_surface::Binding&& binding) {
    State& s = state();
    level_peaks::note(level_peaks::List::surface_skin, s.scratch.skin.size() + 1, kMaxDraws);
    if (s.scratch.skin.size() >= kMaxDraws)
        return false;
    s.scratch.skin.push_back(std::move(binding));
    return true;
}

inline bool considerHands(level_model_surface::Binding&& binding) {
    State& s = state();
    level_peaks::note(level_peaks::List::surface_hands, s.scratch.hands.size() + 1, kMaxDraws);
    if (s.scratch.hands.size() >= kMaxDraws)
        return false;
    s.scratch.hands.push_back(std::move(binding));
    return true;
}

// Exact-identity lookup before any per-draw work: returns the resident
// immutable geometry for this source block, influence count and full replica
// row count, or null on miss. Hit path allocates nothing, populates nothing
// and rescans no replica: the caller reuses the entry directly.
inline std::shared_ptr<const Geometry> findGeometry(
    const void* vertexBlock, uint32_t influences, uint32_t rows) {
    if (vertexBlock == nullptr || rows < 1u || rows > level_model_surface::maxVertices)
        return nullptr;
    const State& s = state();
    const GeometryKey key{vertexBlock, influences, rows};
    const auto found = s.geometry.find(key);
    if (found != s.geometry.end())
        return found->second.geometry;
    return nullptr;
}

// First-miss budget gate before any allocation: the row range, the resident
// entry-count cap and the resident byte cap. Null error means affordable.
inline bool checkGeometryBudget(uint32_t rows, const char*& error) {
    error = nullptr;
    if (rows < 1u || rows > level_model_surface::maxVertices) {
        error = "model_geometry_row_range";
        return false;
    }
    const State& s = state();
    if (s.geometry.size() >= level_model_surface::maxGeometries) {
        error = "model_geometry_count_budget";
        return false;
    }
    const uint64_t bytes = static_cast<uint64_t>(rows) * sizeof(Vertex);
    if (s.geometryBytes + bytes > level_model_surface::maxGeometryBytes) {
        error = "model_geometry_byte_budget";
        return false;
    }
    return true;
}

// Immutable geometry for one sanitized full-replica vertex array. The caller
// looks the exact identity up with findGeometry first and only calls this on
// a miss after checkGeometryBudget passed, so this never rechecks the cache:
// it moves the sanitized vertices in (no copy), hashes the whole 32-byte
// array once, validates fail-closed and logs exactly one LEVELMODELGEOM row:
// the lowercase zero-padded hex16 hash, the row count, the repaired-row
// count and the nonfinite-row count (unsigned decimal, no pointers, fixture
// names or file names). Null return carries a model_* token in error; the
// caller fails the view loudly with it.
inline std::shared_ptr<const Geometry> publishGeometry(
    const void* vertexBlock, uint32_t influences, uint32_t rows,
    std::vector<Vertex>&& verts, uint32_t repaired, uint32_t nonfinite,
    std::shared_ptr<const void> pin, const char*& error) {
    error = nullptr;
    State& s = state();
    if (vertexBlock == nullptr || pin == nullptr) {
        error = "model_geometry_identity_missing";
        return nullptr;
    }
    if (rows < 1u || rows > level_model_surface::maxVertices) {
        error = "model_geometry_row_range";
        return nullptr;
    }
    if (verts.size() != static_cast<size_t>(rows)) {
        error = "model_geometry_size_mismatch";
        return nullptr;
    }
    if (!checkGeometryBudget(rows, error))
        return nullptr;
    const uint64_t bytes = static_cast<uint64_t>(rows) * sizeof(Vertex);
    const uint64_t hash = level_model_surface::detail::hashVerticesLe(verts.data(), verts.size());
    if (hash == 0u) {
        error = "model_geometry_hash_zero";
        return nullptr;
    }
    Geometry built;
    built.hash = hash;
    built.vertices = std::move(verts);
    if (!level_model_surface::validateGeometry(built, true)) {
        error = "model_geometry_invalid";
        return nullptr;
    }
    auto geometry = std::make_shared<const Geometry>(std::move(built));
    GeometryEntry entry;
    entry.geometry = geometry;
    entry.pin = std::move(pin);
    const GeometryKey key{vertexBlock, influences, rows};
    s.geometry.emplace(key, std::move(entry));
    s.geometryBytes += bytes;
    Msg("LEVELMODELGEOM %016llx %u %u %u", static_cast<unsigned long long>(hash), rows, repaired,
        nonfinite);
    return geometry;
}

inline void appendHex8(std::string& line, float word) {
    uint32_t bits = 0;
    std::memcpy(&bits, &word, sizeof(bits));
    char hex[9];
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
    line.push_back(' ');
    line += hex;
}

inline void appendHex16(std::string& line, uint64_t word) {
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(word));
    line.push_back(' ');
    line += hex;
}

// LEVELMODEL <dev> <pip|main> <rigid|skin|hands> <ordinal> <mode>
// <geomHash16> <material8> <scale8> <parallax8> <posX8> <posY8> <posZ8>
// <negX8> <negY8> <negZ8> <tex0Hash16> .. <tex5Hash16>: decimal dev/ordinal/
// mode, float words as lowercase hex8 bit patterns, hashes as lowercase
// zero-padded hex16, absent images as sixteen zeros.
inline std::string formatModelLine(uint32_t dev, bool pip, const char* kind, uint32_t ordinal,
    const level_model_surface::Binding& binding) {
    std::string line = "LEVELMODEL ";
    line += std::to_string(dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    line += kind;
    line.push_back(' ');
    line += std::to_string(ordinal);
    line.push_back(' ');
    line += std::to_string(static_cast<uint32_t>(binding.mode));
    appendHex16(line, binding.geometry ? binding.geometry->hash : 0u);
    appendHex8(line, binding.material);
    appendHex8(line, binding.scale);
    appendHex8(line, binding.parallax);
    appendHex8(line, binding.positive[0]);
    appendHex8(line, binding.positive[1]);
    appendHex8(line, binding.positive[2]);
    appendHex8(line, binding.negative[0]);
    appendHex8(line, binding.negative[1]);
    appendHex8(line, binding.negative[2]);
    for (int i = 0; i < 6; ++i)
        appendHex16(line, binding.images[i] ? binding.images[i]->hash : 0u);
    return line;
}

// Ordered per-draw rows of one sampled deferred view in rigid, skin, hands
// order with per-stream ordinals, logged right after that view's LEVELBRDF
// row. No row in any other mode.
inline void logModel(uint32_t dev, bool pip, const Stream& stream) {
    const char* kinds[3] = {"rigid", "skin", "hands"};
    const std::vector<level_model_surface::Binding>* lists[3] = {
        &stream.rigid, &stream.skin, &stream.hands};
    for (int k = 0; k < 3; ++k) {
        for (uint32_t i = 0; i < static_cast<uint32_t>(lists[k]->size()); ++i)
            Msg("%s", formatModelLine(dev, pip, kinds[k], i, (*lists[k])[i]).c_str());
    }
}

// LEVELMODELCUT <dev> <pip|main> <rigid|skin> <ordinal> <threshold8>: the
// deferred alpha-test threshold of one Mode::Aref binding, the live
// ps_r_alphatest_threshold word the binding was harvested with (never
// texture-derived and never a hardcoded profile value). One row per Aref
// binding of one sampled deferred view: dense rows in the original rigid
// then skin order, each ordinal that binding's own stream ordinal - the
// same number its LEVELMODEL row carries - so every cut row corresponds
// exactly to one mode-2 LEVELMODEL row and no row exists for any other
// mode. threshold8 is the float's IEEE bit pattern as lowercase hex8.
// Aref cannot appear on hands, so the cut grammar has no hands kind.
inline std::string formatCutLine(uint32_t dev, bool pip, const char* kind, uint32_t ordinal,
    float alphaRef) {
    std::string line = "LEVELMODELCUT ";
    line += std::to_string(dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    line += kind;
    line.push_back(' ');
    line += std::to_string(ordinal);
    appendHex8(line, alphaRef);
    return line;
}

// Ordered LEVELMODELCUT rows of one sampled deferred view, right after that
// view's LEVELMODEL rows. No row in any other mode.
inline void logCut(uint32_t dev, bool pip, const Stream& stream) {
    const char* kinds[2] = {"rigid", "skin"};
    const std::vector<level_model_surface::Binding>* lists[2] = {&stream.rigid, &stream.skin};
    for (int k = 0; k < 2; ++k) {
        for (uint32_t i = 0; i < static_cast<uint32_t>(lists[k]->size()); ++i) {
            const level_model_surface::Binding& binding = (*lists[k])[i];
            if (binding.mode != level_model_surface::Mode::Aref)
                continue;
            Msg("%s", formatCutLine(dev, pip, kinds[k], i, binding.alphaRef).c_str());
        }
    }
}

// LEVELMODELPN <dev> <pip|main> <rigid|skin|hands> <ordinal> <lod8>
// <factor8> <16 projection words>: the PN tessellation words of one
// BumpPN/DetailPN/HudPN binding. lod8 is the harvest tessLod bit pattern,
// factor8 the level_model_surface::tessFactor(tessLod) word the live R4
// hull/domain pass consumes and the 16 projection words the row-major
// Device.mProject / Device.mProject_hud copy the binding was harvested with
// (never a combined VP). One row per PN binding of one sampled deferred
// view, dense in the original rigid then skin then hands order, each
// ordinal that binding's own stream ordinal - the same number its
// LEVELMODEL row carries - right after that view's LEVELMODELCUT rows.
// Every float word is its IEEE bit pattern as lowercase hex8; no row exists
// for any other mode.
inline std::string formatPnLine(uint32_t dev, bool pip, const char* kind, uint32_t ordinal,
    const level_model_surface::Binding& binding) {
    std::string line = "LEVELMODELPN ";
    line += std::to_string(dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    line += kind;
    line.push_back(' ');
    line += std::to_string(ordinal);
    appendHex8(line, binding.tessLod);
    appendHex8(line, level_model_surface::tessFactor(binding.tessLod));
    for (int i = 0; i < 16; ++i)
        appendHex8(line, binding.tessProjection[i]);
    return line;
}

// Ordered LEVELMODELPN rows of one sampled deferred view, right after that
// view's LEVELMODELCUT rows. No row in any other mode.
inline void logPN(uint32_t dev, bool pip, const Stream& stream) {
    const char* kinds[3] = {"rigid", "skin", "hands"};
    const std::vector<level_model_surface::Binding>* lists[3] = {
        &stream.rigid, &stream.skin, &stream.hands};
    for (int k = 0; k < 3; ++k) {
        for (uint32_t i = 0; i < static_cast<uint32_t>(lists[k]->size()); ++i) {
            const level_model_surface::Binding& binding = (*lists[k])[i];
            if (!level_model_surface::isPN(binding.mode))
                continue;
            Msg("%s", formatPnLine(dev, pip, kinds[k], i, binding).c_str());
        }
    }
}

} // namespace level_model_bridge
