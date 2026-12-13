#pragma once
// Opt-in -r4_level_inventory side records for actual dynamic submissions
// (docs/DX12_NATIVE_PLAN.md N0). The 4 R4DRAW graphs (pip/main x static/dynamic)
// and the 6 R4CAST lists (pip/main x cascade 0..2) keep classifying dynamic draws
// as fallbacks; DYNINV adds per-submission identity without changing any existing
// line or classification: view, exact ordinal within the scope or list, visual
// type, pass index, geometry index/Base/Start counts, LOD, world-matrix
// fingerprint, world translation, model-name digest, level material id and
// gameplay object id, with explicit `unknown` wherever a field is unavailable.
// `model` and `matrix16` are borrowed: hashed or copied synchronously during
// the call, never retained as aliases, never dereferenced afterwards.
// DYNMAT (paired with each DYNINV record in the same export loop) carries the
// bit-exact world matrix as 16 hex8 words in original memory order, or the
// single token `unknown` when no matrix was supplied, so continuous
// transform drift can be bounded word by word. The copy is by memcpy into
// owned uint32 words; no pointer into the source matrix is retained.
// Capacity: up to kMaxDraw dynamic draws per captured frame (immediate context)
// and up to kMaxCastPool dynamic caster draws across the 6 lists (2048 per
// list; far cascades alone exceed 500 across contexts). Overflow fails the
// capture explicitly (dyn_overflow) instead of truncating silently, mirroring
// the existing record_overflow handling.
// API-neutral: only <cstddef>/<cstdint>, no D3D/DXGI/Vulkan/xrCore types, so the
// R4CASTERS_CPU_TEST harness and the render layer share it. The render layer
// resolves the gameplay CObject id with the same smart_cast the render layer's
// LightTrack uses, guarded against null and invalid ids. Implementation: Muse Spark 1.3.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace r4dyninv {
constexpr unsigned kUnknown = 0xFFFFFFFFu; // explicit unknown marker
constexpr unsigned kModelChars = 64; // incl. NUL; longer names truncate, digest stays exact
constexpr unsigned kMaxDraw = 2048; // dynamic submissions per captured frame (immediate context)
constexpr unsigned kPerList = 2048; // dynamic submissions per shadow list
constexpr unsigned kMaxCastPool = 6 * kPerList; // across the 6 R4CAST lists

// FNV-1a 32-bit; stable across runs and hosts for identical bytes.
inline unsigned hashBytes(unsigned h, const void* data, size_t n) {
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 16777619u; }
    return h;
}
inline unsigned digest(const char* s) {
    if (!s || !*s) return kUnknown;
    unsigned h = 2166136261u;
    for (; *s; ++s) { h ^= static_cast<unsigned char>(*s); h *= 16777619u; }
    return h;
}
// Fingerprint over 16 contiguous floats (Fmatrix storage order), or unknown.
inline unsigned fingerprint(const float* m16) {
    if (!m16) return kUnknown;
    return hashBytes(2166136261u, m16, 16 * sizeof(float));
}
// Bit-exact copy of 16 contiguous floats into owned words, in original memory
// order. Returns false (and zeroes `out`) when `m16` is null. Portable: std
// only, so R4CASTERS_CPU_TEST builds keep working with no engine deps.
inline bool copyMatrixWords(std::uint32_t out[16], const float* m16) {
    if (!m16) {
        std::memset(out, 0, 16 * sizeof(std::uint32_t));
        return false;
    }
    std::memcpy(out, m16, 16 * sizeof(float));
    return true;
}

// Bracket parameters at the dynamic-graph call site. `model` is borrowed: the
// callee copies or hashes it during the call and never retains it. `matrix16`
// is 16 contiguous floats (Fmatrix storage order: translation at [12..14]).
struct Begin {
    unsigned object = kUnknown; // gameplay CObject id (u16 widened), or unknown
    unsigned type = kUnknown; // dxRender_Visual::Type (MT_*), or unknown
    const char* model = nullptr; // stable model debug name, or null
    unsigned material = 0; // level shader id, 0 = unknown
    unsigned pass = 0; // pass index
    float lod = 0.f;
    const float* matrix16 = nullptr;
};

struct Entry {
    unsigned view = 0; // 0 = pip, 1 = main
    unsigned cascade = 0; // cast lists: 0..2; draw scopes: 0 (n/a)
    unsigned scope = 0; // draw: scope index; cast: context id (export joins lists)
    unsigned ordinal = 0; // record index within the scope (draw) or list (cast)
    unsigned list = 0; // cast: list index within the context; draw: 0
    unsigned type = kUnknown;
    unsigned pass = 0;
    unsigned count = 0; // index count (0 for non-indexed)
    unsigned base = 0;
    unsigned start = 0;
    float lod = 0.f;
    unsigned xfp = kUnknown;
    float trans[3] = {}; // world translation, for pinpointing divergences (valid when xfp is known)
    unsigned digestValue = kUnknown;
    unsigned material = 0;
    unsigned object = kUnknown; // gameplay CObject id (u16 widened), or unknown
    char model[kModelChars] = {};
    std::uint32_t matrix[16] = {}; // bit-exact world matrix words (DYNMAT), valid when hasMatrix
    bool hasMatrix = false; // false = matrix missing, DYNMAT prints `unknown`
};
} // namespace r4dyninv
