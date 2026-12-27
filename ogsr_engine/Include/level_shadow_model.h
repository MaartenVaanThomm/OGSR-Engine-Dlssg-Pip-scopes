#pragma once
// N7 M2 portable dynamic shadow caster packet (B). Standalone standard C++20
// header (C++ standard library + level_skin.h + level_model_surface.h only):
// no D3D/DXGI/Vulkan/engine types appear here. level_shadow.h includes this
// header and appends one models vector per cascade, so the producer, both
// render adapters and the observer validate the same words. Additive only:
// every earlier mode keeps its exact previous bytes.
//
// One Vertex is one 44-byte local-space row: position, uv, four uint16
// joints and four float weights (offsets 0, 12, 20, 28). One Mesh is one
// shared immutable geometry (influences 0..4 plus whole vb/ib plus the
// cached maxJoint). One Draw references that geometry through a
// shared_ptr<const Mesh> and carries the gameplay identity (ordinal, type,
// object, child, model), the mesh hash of the whole immutable vb/ib payload
// (never a hardware read), the selected triangle window (first/count/
// vertices), lod, both row-major 16-float world matrices (objectWorld and
// world), the row-major WVP, the active bone palette and the optional
// cutout alpha image plus its threshold. No pointer values appear in any
// hash; no production scene ids or paths appear here.
//
// meshHash: FNV-1a 64 over the uint32 influences, vb size and ib size, then
// the whole VB rows (position and uv floats as raw bits, joints as uint16
// little endian, weights as raw bits) and the whole uint16 IB little
// endian, explicit little-endian field hashing like level_skin::meshHash,
// never across padding.
//
// validateMesh: full rehash (stored hash must be nonzero and match) plus a
// full rescan that recomputes maxJoint (the stored copy must match). Rigid
// (influences 0) needs every joint and weight exactly zero; nonrigid
// (1..4) reuses level_skin::detail::validVertex semantics on a
// level_skin::Vertex populated with normal +Z (missing slots joint and
// weight zero, explicit weights in [0,1], float32-sequential residual in
// [-1/255-1e-5, 1.00001], weights summing within 1e-5 of 1), plus residual
// weight equality within 1e-5 of the sequential 1-minus-explicitWeights
// reconstruction, finite uv, and every used joint id below 128. Rejects any
// non-finite pos/uv/weight, vertex count outside 1..65536, empty or
// oversized IB (over 3145728 indices), any index outside the full VB, and
// influence counts above 4.
//
// validateDraw: fail-closed per-draw rules against the cascade transform.
// A null or non-finite transform is rejected on both paths (the WVP bound
// is vacuous on infinities). With inspect=true the full validateMesh plus
// validateImage(*alpha, true) rehash runs; with inspect=false only O(1)
// immutable metadata (nonzero hash, influences 0..4, vb/ib container caps,
// cached maxJoint below 128), the active palette, the selected index
// window, finite/affine matrix checks and validateImage(*alpha, false) run,
// with no vertex or hash rescans. Both paths enforce: type 4 or 5, object < 65535, nonzero model, finite lod in
// [0.09,1], first+count inside the IB, count a positive multiple of 3,
// 0 < vertices <= vb.size(), every selected index below vertices, finite
// affine row-major objectWorld and world ([3,7,11,15] = 0,0,0,1), finite
// wvp matching the double-precision row product world*cascade within
// 1e-5*(sum of abs terms + abs reference) per element, rigid palette empty
// with cached maxJoint zero, nonrigid palettes of 1..128 finite bone rows with
// maxJoint < palette.size() and world bitwise identical to objectWorld,
// alpha images passing validateImage with a finite threshold in [0,1], and
// an exactly zero threshold when no alpha image is present.
// Author: Muse Spark 1.3 (Meta, T3 Code)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "level_model_surface.h"
#include "level_skin.h"

namespace level_shadow_model {

struct Vertex {
    float position[3]{};
    float uv[2]{};
    std::uint16_t joints[4]{};
    float weights[4]{};
};
static_assert(sizeof(Vertex) == 44, "level_shadow_model::Vertex must be 44 bytes");
static_assert(offsetof(Vertex, position) == 0, "position must sit at byte 0");
static_assert(offsetof(Vertex, uv) == 12, "uv must sit at byte 12");
static_assert(offsetof(Vertex, joints) == 20, "joints must sit at byte 20");
static_assert(offsetof(Vertex, weights) == 28, "weights must sit at byte 28");

struct Mesh {
    std::uint32_t influences = 0;
    std::uint32_t maxJoint = 0;
    std::vector<Vertex> vb{};
    std::vector<std::uint16_t> ib{};
    std::uint64_t hash = 0;
};

struct Draw {
    std::uint32_t ordinal = 0;
    std::uint32_t type = 0;
    std::uint32_t object = 0;
    std::uint32_t child = 0;
    std::uint64_t model = 0;
    float lod = 0.f;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
    std::uint32_t vertices = 0;
    float objectWorld[16]{};
    float world[16]{};
    float wvp[16]{};
    std::shared_ptr<const Mesh> mesh{};
    std::vector<level_skin::Bone> palette{};
    std::shared_ptr<const level_model_surface::Image> alpha{};
    float alphaRef = 0.f;
};

inline std::uint64_t meshHash(const Mesh& m);

namespace detail {

inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
inline constexpr std::uint64_t kMaxVertices = 65536;
inline constexpr std::uint64_t kMaxIndices = 3145728;
inline constexpr std::uint64_t kMaxBones = 128;
inline constexpr std::uint32_t kMaxJointId = 128;
inline constexpr double kWvpTolerance = 1e-5;
// Absolute part of the WVP bound. A level camera leaves denormals in the view
// matrix; an element made of them alone (about 1e-40) differs from the double
// reference by rounding or flush-to-zero far more than 1e-5 of itself.
inline constexpr double kWvpFloor = 1e-30;
inline constexpr float kMinLod = 0.09f;
inline constexpr float kMaxLod = 1.f;
inline constexpr float kResidualTolerance = 1e-5f;

inline void fnvByte(std::uint64_t& state, std::uint8_t b) {
    state ^= static_cast<std::uint64_t>(b);
    state *= kFnvPrime;
}

inline void fnvU16(std::uint64_t& state, std::uint16_t v) {
    fnvByte(state, static_cast<std::uint8_t>(v & 0xFFu));
    fnvByte(state, static_cast<std::uint8_t>((v >> 8) & 0xFFu));
}

inline void fnvU32(std::uint64_t& state, std::uint32_t v) {
    fnvByte(state, static_cast<std::uint8_t>(v & 0xFFu));
    fnvByte(state, static_cast<std::uint8_t>((v >> 8) & 0xFFu));
    fnvByte(state, static_cast<std::uint8_t>((v >> 16) & 0xFFu));
    fnvByte(state, static_cast<std::uint8_t>((v >> 24) & 0xFFu));
}

inline std::uint32_t floatBits(float v) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

inline void fnvFloat(std::uint64_t& state, float v) {
    fnvU32(state, floatBits(v));
}

inline bool finiteMatrix(const float m[16]) {
    for (std::uint32_t i = 0; i < 16u; ++i) {
        if (!std::isfinite(m[i]))
            return false;
    }
    return true;
}

inline bool affineMatrix(const float m[16]) {
    return m[3] == 0.0f && m[7] == 0.0f && m[11] == 0.0f && m[15] == 1.0f;
}

// One amortized pass over an immutable mesh: the whole-payload hash plus
// the per-vertex rules, plus the largest referenced joint index of the
// used lanes for the per-draw palette bound.
struct MeshCheck {
    std::uint64_t hash = 0;
    bool valid = false;
    std::uint32_t maxJoint = 0;
};

inline MeshCheck checkMesh(const Mesh& m) {
    MeshCheck c;
    c.hash = level_shadow_model::meshHash(m);
    if (m.influences > 4u)
        return c;
    if (m.vb.empty() || static_cast<std::uint64_t>(m.vb.size()) > kMaxVertices)
        return c;
    if (m.ib.empty() || static_cast<std::uint64_t>(m.ib.size()) > kMaxIndices)
        return c;
    for (std::uint16_t index : m.ib) {
        if (static_cast<std::uint64_t>(index) >= static_cast<std::uint64_t>(m.vb.size()))
            return c;
    }
    if (m.influences == 0u) {
        for (const Vertex& v : m.vb) {
            for (std::uint32_t i = 0; i < 3u; ++i) {
                if (!std::isfinite(v.position[i]))
                    return c;
            }
            for (std::uint32_t i = 0; i < 2u; ++i) {
                if (!std::isfinite(v.uv[i]))
                    return c;
            }
            for (std::uint32_t i = 0; i < 4u; ++i) {
                if (v.joints[i] != 0u || v.weights[i] != 0.0f)
                    return c;
            }
        }
        c.valid = true;
        return c;
    }
    std::uint32_t maxJoint = 0;
    for (const Vertex& v : m.vb) {
        for (std::uint32_t i = 0; i < 2u; ++i) {
            if (!std::isfinite(v.uv[i]))
                return c;
        }
        level_skin::Vertex sk{};
        for (std::uint32_t i = 0; i < 3u; ++i)
            sk.position[i] = v.position[i];
        sk.normal[0] = 0.0f;
        sk.normal[1] = 0.0f;
        sk.normal[2] = 1.0f;
        for (std::uint32_t i = 0; i < 4u; ++i) {
            sk.joints[i] = v.joints[i];
            sk.weights[i] = v.weights[i];
        }
        if (!level_skin::detail::validVertex(sk, m.influences, maxJoint))
            return c;
        // The stored residual must reproduce the sequential float32
        // 1-minus-explicitWeights reconstruction, exactly like the producer
        // packs it; validVertex above only bounds the reconstructed value.
        const std::uint32_t residual = level_skin::detail::residualSlot(m.influences);
        float computed = 1.0f;
        for (std::uint32_t i = 0; i < m.influences; ++i) {
            if (i == residual)
                continue;
            computed -= sk.weights[i];
        }
        if (!(std::fabs(sk.weights[residual] - computed) <= kResidualTolerance))
            return c;
        if (maxJoint >= kMaxJointId)
            return c;
    }
    c.maxJoint = maxJoint;
    c.valid = true;
    return c;
}

} // namespace detail

inline std::uint64_t meshHash(const Mesh& m) {
    std::uint64_t state = detail::kFnvOffsetBasis;
    // Influences and the whole vb/ib sizes first, then every whole 44-byte
    // VB row (position and uv floats as raw bits, uint16 joints, weights as
    // raw bits) and every uint16 index as explicit little-endian words, no
    // padding, even beyond the selected window.
    detail::fnvU32(state, m.influences);
    detail::fnvU32(state, static_cast<std::uint32_t>(m.vb.size()));
    detail::fnvU32(state, static_cast<std::uint32_t>(m.ib.size()));
    for (const Vertex& v : m.vb) {
        for (std::uint32_t i = 0; i < 3u; ++i)
            detail::fnvFloat(state, v.position[i]);
        for (std::uint32_t i = 0; i < 2u; ++i)
            detail::fnvFloat(state, v.uv[i]);
        for (std::uint32_t i = 0; i < 4u; ++i)
            detail::fnvU16(state, v.joints[i]);
        for (std::uint32_t i = 0; i < 4u; ++i)
            detail::fnvFloat(state, v.weights[i]);
    }
    for (std::uint16_t index : m.ib)
        detail::fnvU16(state, index);
    return state;
}

namespace detail {
inline level_mesh_check::Cache<Mesh, bool>& indexCache() {
    static level_mesh_check::Cache<Mesh, bool> cache;
    return cache;
}
} // namespace detail

inline bool validateMesh(const Mesh& m) {
    if (m.hash == 0u)
        return false;
    const detail::MeshCheck c = detail::checkMesh(m);
    return c.valid && c.hash == m.hash && c.maxJoint == m.maxJoint;
}

inline bool validateDraw(const Draw& d, const float transform[16], bool inspect) {
    if (!d.mesh || transform == nullptr)
        return false;
    // The WVP bound below is vacuous on a non-finite transform (Inf <= Inf
    // passes), so the transform is rejected up front on both paths.
    for (std::uint32_t i = 0; i < 16u; ++i) {
        if (!std::isfinite(transform[i]))
            return false;
    }
    std::uint32_t maxJoint = 0;
    if (inspect) {
        const detail::MeshCheck c = detail::checkMesh(*d.mesh);
        if (!c.valid || c.hash == 0u || c.hash != d.mesh->hash || c.maxJoint != d.mesh->maxJoint)
            return false;
        maxJoint = c.maxJoint;
    } else {
        // O(1) immutable metadata only: the full vertex and hash rescan ran
        // at publication and on first backend registration. The container
        // caps still apply here so a mutated oversized mesh fails closed
        // without a rescan.
        if (d.mesh->hash == 0u || d.mesh->influences > 4u)
            return false;
        if (d.mesh->vb.empty() ||
            static_cast<std::uint64_t>(d.mesh->vb.size()) > detail::kMaxVertices)
            return false;
        if (d.mesh->ib.empty() ||
            static_cast<std::uint64_t>(d.mesh->ib.size()) > detail::kMaxIndices)
            return false;
        maxJoint = d.mesh->maxJoint;
        if (maxJoint >= detail::kMaxJointId)
            return false;
    }
    const Mesh& geometry = *d.mesh;
    if (d.type != 4u && d.type != 5u)
        return false;
    if (d.object >= 65535u)
        return false;
    if (d.model == 0u)
        return false;
    if (!std::isfinite(d.lod) || d.lod < detail::kMinLod || d.lod > detail::kMaxLod)
        return false;
    if (d.count == 0u || (d.count % 3u) != 0u)
        return false;
    if (static_cast<std::uint64_t>(d.first) + static_cast<std::uint64_t>(d.count) >
        static_cast<std::uint64_t>(geometry.ib.size()))
        return false;
    if (d.vertices == 0u ||
        static_cast<std::uint64_t>(d.vertices) > static_cast<std::uint64_t>(geometry.vb.size()))
        return false;
    // inspect is the full publication-time check and always scans; the
    // per-frame path scans each window of a published mesh once. Callers are
    // noexcept, so a failed cache allocation falls back to the plain scan.
    const auto scan = [&] {
        for (std::uint32_t i = 0; i < d.count; ++i) {
            if (static_cast<std::uint32_t>(geometry.ib[static_cast<std::size_t>(d.first) + i]) >= d.vertices)
                return false;
        }
        return true;
    };
    bool below = false;
    if (inspect) {
        below = scan();
    } else {
        try {
            below = detail::indexCache().indicesBelow(d.mesh, d.first, d.count, d.vertices);
        } catch (...) {
            below = scan();
        }
    }
    if (!below)
        return false;
    if (!detail::finiteMatrix(d.objectWorld) || !detail::affineMatrix(d.objectWorld))
        return false;
    if (!detail::finiteMatrix(d.world) || !detail::affineMatrix(d.world))
        return false;
    if (!detail::finiteMatrix(d.wvp))
        return false;
    // Row-major reference world*cascade in double precision (R4 backend
    // order); each element must land within the forward error bound of its
    // four-term sum.
    for (std::uint32_t e = 0; e < 16u; ++e) {
        const std::uint32_t row = e / 4u;
        const std::uint32_t col = e % 4u;
        double reference = 0.0;
        double absSum = 0.0;
        for (std::uint32_t k = 0; k < 4u; ++k) {
            const double term =
                static_cast<double>(d.world[row * 4u + k]) * static_cast<double>(transform[k * 4u + col]);
            reference += term;
            absSum += (term >= 0.0 ? term : -term);
        }
        const double stored = static_cast<double>(d.wvp[e]);
        const double diff = stored >= reference ? stored - reference : reference - stored;
        const double absRef = reference >= 0.0 ? reference : -reference;
        if (!(diff <= detail::kWvpTolerance * (absSum + absRef) + detail::kWvpFloor))
            return false;
    }
    if (geometry.influences == 0u) {
        // A rigid mesh references no joints: the cached maxJoint must read
        // back zero on both paths before the selected range is scanned.
        if (maxJoint != 0u || !d.palette.empty())
            return false;
    } else {
        const std::uint64_t bones = static_cast<std::uint64_t>(d.palette.size());
        if (bones == 0u || bones > detail::kMaxBones)
            return false;
        if (static_cast<std::uint64_t>(maxJoint) >= bones)
            return false;
        for (const level_skin::Bone& b : d.palette) {
            for (std::uint32_t r = 0; r < 12u; ++r) {
                if (!std::isfinite(b.rows[r]))
                    return false;
            }
        }
        if (std::memcmp(d.world, d.objectWorld, sizeof(d.world)) != 0)
            return false;
    }
    if (d.alpha) {
        if (!validateImage(*d.alpha, inspect))
            return false;
        if (!std::isfinite(d.alphaRef) || d.alphaRef < 0.0f || d.alphaRef > 1.0f)
            return false;
    } else if (d.alphaRef != 0.0f) {
        return false;
    }
    return true;
}

} // namespace level_shadow_model
