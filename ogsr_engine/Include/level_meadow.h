#pragma once
// N7 meadow grass contract v1. Portable, standalone standard C++20 header
// (standard library + level_model_assets.h only): grass mesh replicas,
// per-batch instances, LOD quad replicas and one harvest Stream. No
// D3D/DXGI/DirectXTex/engine types appear here. Hashes are FNV-1a 64 over
// exact tight little-endian bytes. Shadow wind direction/velocity/anim,
// trees.w and the waves texture index already live in the shadow view
// words; this header owns no shadow data and duplicates none of it.
// Meadow grass contract by Muse Spark (Meta, T3 Code).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "level_model_assets.h"

namespace level_meadow {

using Image = level_model_surface::Image;

// One grass-vertex payload: 6 floats (position, normal-projected tangent
// frame and tuft uv in harvest order). Single array, so indexing data[0..6)
// never crosses struct fields.
struct Vertex {
    float data[6]{};
};
static_assert(sizeof(Vertex) == 24, "level_meadow::Vertex must be 24 bytes");
static_assert(offsetof(Vertex, data) % 4 == 0, "Vertex::data must sit at a 4-byte offset");

// One grass-instance payload: 20 floats in harvest word order. Word 13 is
// the instance alpha in (0, 1], word 14 the wave flag (exactly 0 or 1),
// words 15 and 19 reserved and exactly 0; every other word is finite with
// no further range contract.
struct Instance {
    float data[20]{};
};
static_assert(sizeof(Instance) == 80, "level_meadow::Instance must be 80 bytes");
static_assert(offsetof(Instance, data) % 4 == 0, "Instance::data must sit at a 4-byte offset");

// One LOD-quad vertex: the two end positions, the two end normals, the sun
// attenuation word, the two end uvs and the two packed rgbh words. Each
// member array is visited on its own; code here never steps across members
// with pointer arithmetic.
struct LodVertex {
    float p0[3]{};
    float p1[3]{};
    float n0[3]{};
    float n1[3]{};
    std::uint32_t sunAf = 0;
    float t0[2]{};
    float t1[2]{};
    std::uint32_t rgbh0 = 0;
    std::uint32_t rgbh1 = 0;
};
static_assert(sizeof(LodVertex) == 76, "level_meadow::LodVertex must be 76 bytes");
static_assert(offsetof(LodVertex, p0) % 4 == 0, "LodVertex::p0 must sit at a 4-byte offset");
static_assert(offsetof(LodVertex, p1) % 4 == 0, "LodVertex::p1 must sit at a 4-byte offset");
static_assert(offsetof(LodVertex, n0) % 4 == 0, "LodVertex::n0 must sit at a 4-byte offset");
static_assert(offsetof(LodVertex, n1) % 4 == 0, "LodVertex::n1 must sit at a 4-byte offset");
static_assert(offsetof(LodVertex, sunAf) % 4 == 0, "LodVertex::sunAf must sit at a 4-byte offset");
static_assert(offsetof(LodVertex, t0) % 4 == 0, "LodVertex::t0 must sit at a 4-byte offset");
static_assert(offsetof(LodVertex, t1) % 4 == 0, "LodVertex::t1 must sit at a 4-byte offset");
static_assert(offsetof(LodVertex, rgbh0) % 4 == 0, "LodVertex::rgbh0 must sit at a 4-byte offset");
static_assert(offsetof(LodVertex, rgbh1) % 4 == 0, "LodVertex::rgbh1 must sit at a 4-byte offset");

// Full grass mesh replica in load order: tight vertices then tight indices.
struct Mesh {
    std::vector<Vertex> vertices{};
    std::vector<std::uint16_t> indices{};
    std::uint64_t hash = 0;
};

// One grass batch: the object ordinal, the shared mesh replica, the shared
// base image and the instance payloads in harvest order.
struct Grass {
    std::uint32_t object = 0;
    std::shared_ptr<const Mesh> mesh;
    std::shared_ptr<const Image> base;
    std::vector<Instance> instances{};
};

// One LOD group: the shared base/hemi images and the quad vertices, a
// multiple of 4 (one quad per 4 vertices) in harvest order.
struct Lod {
    std::shared_ptr<const Image> base;
    std::shared_ptr<const Image> hemi;
    std::vector<LodVertex> vertices{};
};

// Harvest stream. Inactive means every word exact zero and both lists empty.
// Active generation is nonzero; alphaRef/gloss sit inside [0, 1]; align is
// exactly 0 or 1; grass/setup/benders are all finite; setup.w is a whole
// count inside [0, 16]. Empty lod/batch lists stay legal on an active
// stream.
struct Stream {
    bool active = false;
    std::uint32_t generation = 0;
    float alphaRef = 0;
    float gloss = 0;
    float align = 0;
    float grass[4]{};
    float setup[4]{};
    float benders[32][4]{};
    std::vector<Lod> lods{};
    std::vector<Grass> batches{};
};

inline constexpr std::uint32_t kMaxObjects = 64;
inline constexpr std::uint32_t kMaxBatches = 1024;
inline constexpr std::uint32_t kMaxBatchInstances = 8192;
inline constexpr std::uint32_t kMaxTotalInstances = 524288;
inline constexpr std::uint32_t kMaxLods = 4096;
inline constexpr std::uint32_t kMaxLodQuads = 16384;
inline constexpr std::uint32_t kMaxTotalQuads = 65536;

// A LOD item with a non-finite screen size (NaN lod_factor from a sphere
// smaller than its box) is packed by R4 with fade alpha 0, and lod.ps clips
// every pixel of it. It draws nothing, so it is left out.
inline bool lodDraws(float ssa)
{
    return std::isfinite(ssa);
}

// The count of items left out, reported when it first appears and each time it
// grows within one level generation.
struct LodSkips
{
    std::uint32_t generation = 0;
    std::uint32_t most = 0;

    bool note(std::uint32_t level, std::uint32_t count)
    {
        if (level != generation)
        {
            generation = level;
            most = 0;
        }
        if (count <= most)
            return false;
        most = count;
        return true;
    }
};
inline constexpr std::uint32_t kMaxMeshVertices = 65536;
inline constexpr std::uint32_t kMaxMeshIndices = 393216;
inline constexpr std::uint32_t kMaxSetupCount = 16;

// R4 passes the bender setting through as a float and the grass shader loops
// while b < y, so a fractional y runs ceil(y) benders.
inline float benderCount(float y) noexcept {
    return std::ceil(y);
}

namespace detail {

inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL; // 0xcbf29ce484222325
inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

inline void hashU16Le(std::uint16_t value, std::uint64_t& state) noexcept {
    state ^= static_cast<std::uint64_t>(value & 0xFFu);
    state *= kFnvPrime;
    state ^= static_cast<std::uint64_t>((value >> 8) & 0xFFu);
    state *= kFnvPrime;
}

inline void hashFloatLe(float value, std::uint64_t& state) noexcept {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    for (int b = 0; b < 4; ++b) {
        state ^= static_cast<std::uint64_t>((bits >> (8 * b)) & 0xFFu);
        state *= kFnvPrime;
    }
}

inline void hashU32Le(std::uint32_t value, std::uint64_t& state) noexcept {
    for (int b = 0; b < 4; ++b) {
        state ^= static_cast<std::uint64_t>((value >> (8 * b)) & 0xFFu);
        state *= kFnvPrime;
    }
}

inline bool allFinite(const float* values, std::size_t count) noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        if (!std::isfinite(values[i]))
            return false;
    }
    return true;
}

inline bool allZero(const float* values, std::size_t count) noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        if (values[i] != 0.f)
            return false;
    }
    return true;
}

inline bool finiteLodVertex(const LodVertex& v) noexcept {
    return allFinite(v.p0, 3) && allFinite(v.p1, 3) && allFinite(v.n0, 3) && allFinite(v.n1, 3) &&
           allFinite(v.t0, 2) && allFinite(v.t1, 2);
}

inline bool finiteInstance(const Instance& in) noexcept {
    return allFinite(in.data, 20);
}

} // namespace detail

// FNV-1a 64 over the concatenated tight little-endian vertex floats then
// the little-endian uint16 indices, in order, with no length words. An empty
// mesh hashes to the offset basis.
inline std::uint64_t hashMesh(const Mesh& mesh) noexcept {
    std::uint64_t state = detail::kFnvOffsetBasis;
    for (const Vertex& v : mesh.vertices) {
        for (float f : v.data)
            detail::hashFloatLe(f, state);
    }
    for (std::uint16_t index : mesh.indices)
        detail::hashU16Le(index, state);
    return state;
}

// Fail-closed mesh check: 1..65536 vertices, 3..393216 indices that form a
// triangle multiple, and a nonzero hash. inspect adds the finite-vertex
// scan, the per-index bounds check and the rehash comparison. No hidden
// allocation, no I/O.
inline bool validateMesh(const Mesh& mesh, bool inspect) noexcept {
    if (mesh.vertices.empty() || mesh.vertices.size() > kMaxMeshVertices)
        return false;
    if (mesh.indices.size() < 3u || mesh.indices.size() > kMaxMeshIndices)
        return false;
    if ((mesh.indices.size() % 3u) != 0u)
        return false;
    if (mesh.hash == 0u)
        return false;
    if (!inspect)
        return true;
    for (const Vertex& v : mesh.vertices) {
        if (!detail::allFinite(v.data, 6))
            return false;
    }
    const std::size_t vertexCount = mesh.vertices.size();
    for (std::uint16_t index : mesh.indices) {
        if (static_cast<std::size_t>(index) >= vertexCount)
            return false;
    }
    return hashMesh(mesh) == mesh.hash;
}

// Fail-closed stream check. Inactive requires every word exact zero and both
// lists empty. Active requires a nonzero generation, finite words,
// alphaRef/gloss inside [0, 1], align exactly 0 or 1, setup.w a whole count
// inside [0, 16], at most 1024 batches totalling at most 524288 instances
// and at most 4096 LOD groups totalling at most 65536 quads; counts are
// bounded before any payload scan. Every batch carries a validated mesh, a
// validated base image and 1..8192 instances; batches sort nondecreasing by
// object inside [0, 63] and a repeated object keeps the identical mesh and
// base owners. Every instance word is finite, word 13 sits inside (0, 1],
// word 14 is exactly 0 or 1 and words 15/19 are exactly 0, checked on both
// the fast and the inspect path. Every LOD group carries validated
// base/hemi images and 1..16384 quads (a nonzero multiple of 4 vertices)
// with all position/normal/uv words finite. inspect selects the mesh
// finite/index/rehash scan and the image rehash.
inline bool validate(const Stream& stream, bool inspect) noexcept {
    if (!stream.active) {
        if (stream.generation != 0u)
            return false;
        if (stream.alphaRef != 0.f || stream.gloss != 0.f || stream.align != 0.f)
            return false;
        if (!detail::allZero(stream.grass, 4) || !detail::allZero(stream.setup, 4))
            return false;
        for (const auto& row : stream.benders) {
            if (!detail::allZero(row, 4))
                return false;
        }
        return stream.lods.empty() && stream.batches.empty();
    }
    if (stream.generation == 0u)
        return false;
    if (!std::isfinite(stream.alphaRef) || stream.alphaRef < 0.f || stream.alphaRef > 1.f)
        return false;
    if (!std::isfinite(stream.gloss) || stream.gloss < 0.f || stream.gloss > 1.f)
        return false;
    if (stream.align != 0.f && stream.align != 1.f)
        return false;
    if (!detail::allFinite(stream.grass, 4))
        return false;
    if (!detail::allFinite(stream.setup, 4))
        return false;
    if (std::trunc(stream.setup[3]) != stream.setup[3] || stream.setup[3] < 0.f ||
        stream.setup[3] > static_cast<float>(kMaxSetupCount))
        return false;
    for (const auto& row : stream.benders) {
        if (!detail::allFinite(row, 4))
            return false;
    }
    // Bound every count before scanning any payload.
    if (stream.batches.size() > kMaxBatches)
        return false;
    if (stream.lods.size() > kMaxLods)
        return false;
    std::uint64_t totalInstances = 0;
    for (const Grass& batch : stream.batches) {
        if (batch.instances.empty() || batch.instances.size() > kMaxBatchInstances)
            return false;
        totalInstances += batch.instances.size();
        if (totalInstances > kMaxTotalInstances)
            return false;
    }
    std::uint64_t totalQuads = 0;
    for (const Lod& lod : stream.lods) {
        if ((lod.vertices.size() % 4u) != 0u)
            return false;
        const std::uint64_t quads = static_cast<std::uint64_t>(lod.vertices.size()) / 4u;
        if (quads < 1u || quads > kMaxLodQuads)
            return false;
        totalQuads += quads;
        if (totalQuads > kMaxTotalQuads)
            return false;
    }
    for (std::size_t i = 0; i < stream.batches.size(); ++i) {
        const Grass& batch = stream.batches[i];
        if (batch.object >= kMaxObjects)
            return false;
        if (i > 0) {
            if (batch.object < stream.batches[i - 1].object)
                return false;
            if (batch.object == stream.batches[i - 1].object &&
                (batch.mesh != stream.batches[i - 1].mesh || batch.base != stream.batches[i - 1].base))
                return false;
        }
        if (!batch.mesh || !validateMesh(*batch.mesh, inspect))
            return false;
        if (!batch.base || !level_model_surface::validateImage(*batch.base, inspect))
            return false;
        for (const Instance& in : batch.instances) {
            if (!detail::finiteInstance(in))
                return false;
            if (!(in.data[13] > 0.f) || !(in.data[13] <= 1.f))
                return false;
            if (in.data[14] != 0.f && in.data[14] != 1.f)
                return false;
            if (in.data[15] != 0.f || in.data[19] != 0.f)
                return false;
        }
    }
    for (const Lod& lod : stream.lods) {
        if (!lod.base || !level_model_surface::validateImage(*lod.base, inspect))
            return false;
        if (!lod.hemi || !level_model_surface::validateImage(*lod.hemi, inspect))
            return false;
        for (const LodVertex& v : lod.vertices) {
            if (!detail::finiteLodVertex(v))
                return false;
        }
    }
    return true;
}

} // namespace level_meadow
