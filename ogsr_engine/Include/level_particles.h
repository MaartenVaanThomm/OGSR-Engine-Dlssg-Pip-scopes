#pragma once
// N7 M4 portable particle stream API (C++20, stdlib + level_model_assets.h only).
// No D3D/DXGI/engine types. Producers fill Stream; consumers validate/consume.
// Frozen std-only C++20 API in namespace level_particles.
// Author: Nemotron 3 Ultra (NVIDIA, T3 Code).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "level_model_assets.h"

namespace level_particles {

enum class Phase : uint32_t { Additive = 1, Sorted = 2, Distortion = 3 };
enum class Blend : uint32_t { Add = 1, AlphaAdd = 2, Alpha = 3 };
// Particle definitions with culling enabled (R4: CULL_CCW culls back faces, CULL_CW front faces).
enum class Cull : uint32_t { None = 0, Back = 1, Front = 2 };

// 24-byte particle vertex: position[3] at 0, color at 12, uv[2] at 16.
struct Vertex {
    float position[3]{};
    uint32_t color = 0;
    float uv[2]{};
};
static_assert(sizeof(Vertex) == 24, "level_particles::Vertex must be 24 bytes");
static_assert(offsetof(Vertex, position) == 0, "position must sit at byte 0");
static_assert(offsetof(Vertex, color) == 12, "color must sit at byte 12");
static_assert(offsetof(Vertex, uv) == 16, "uv must sit at byte 16");

struct Draw {
    Phase phase{};
    Blend blend{};
    uint32_t ordinal = 0;
    std::shared_ptr<const level_model_surface::Image> image{};
    std::vector<Vertex> vertices{};
    Cull cull = Cull::None;
    // HUD-mode sprite: drawn with Stream::hudViewProjection in the near depth range.
    bool hud = false;
};

struct Stream {
    bool active = false;
    uint32_t generation = 0;
    float fogPlane[4]{};
    std::vector<Draw> draws{};
    // All zero unless a draw is HUD-mode.
    float hudViewProjection[16]{};
};

// R4 draws HUD-mode particles with the viewport depth range [0, kHudMaxDepth].
inline constexpr float kHudMaxDepth = 0.02f;

inline bool hasHud(const Stream& stream) {
    for (const Draw& d : stream.draws)
        if (d.hud)
            return true;
    return false;
}

// Finite; nonzero when a HUD draw needs it, zero with only world draws. With no
// draws either is valid: validateOptional clears a bad payload and keeps the header.
inline bool validHudMatrix(const Stream& stream) {
    bool nonzero = false;
    for (float f : stream.hudViewProjection) {
        if (!std::isfinite(f))
            return false;
        nonzero |= f != 0.0f;
    }
    return stream.draws.empty() || nonzero == hasHud(stream);
}

// FNV-1a 64-bit over the exact tight little-endian 24-byte vertex stream.
// Each float contributes its 4 IEEE-754 bytes low-byte-first; color as 4 LE bytes.
// No allocation; matches a byte-for-byte independent reference.
inline uint64_t hashVertices(const std::vector<Vertex>& vertices) {
    constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ULL; // 0xcbf29ce484222325
    constexpr uint64_t kFnvPrime = 1099511628211ULL;

    uint64_t state = kFnvOffsetBasis;
    for (const Vertex& v : vertices) {
        // position[3] - 3 floats = 12 bytes LE
        for (float f : v.position) {
            uint32_t bits = 0;
            std::memcpy(&bits, &f, sizeof(bits));
            for (int b = 0; b < 4; ++b) {
                state ^= static_cast<uint64_t>((bits >> (8 * b)) & 0xFFu);
                state *= kFnvPrime;
            }
        }
        // color - uint32_t = 4 bytes LE
        {
            uint32_t bits = v.color;
            for (int b = 0; b < 4; ++b) {
                state ^= static_cast<uint64_t>((bits >> (8 * b)) & 0xFFu);
                state *= kFnvPrime;
            }
        }
        // uv[2] - 2 floats = 8 bytes LE
        for (float f : v.uv) {
            uint32_t bits = 0;
            std::memcpy(&bits, &f, sizeof(bits));
            for (int b = 0; b < 4; ++b) {
                state ^= static_cast<uint64_t>((bits >> (8 * b)) & 0xFFu);
                state *= kFnvPrime;
            }
        }
    }
    return state;
}

// Strict fail-closed stream validation. rehash passed through to validateImage.
// No new static state. Returns false on any violation.
// Inactive stream (active=false) is valid ONLY when generation==0, fogPlane all
// zero, and draws empty; any residue makes it invalid.
inline bool validate(const Stream& stream, bool rehash = false) {
    if (!stream.active) {
        // Inactive: must be fully zero/empty.
        if (stream.generation != 0)
            return false;
        for (int i = 0; i < 4; ++i)
            if (stream.fogPlane[i] != 0.0f)
                return false;
        if (!stream.draws.empty())
            return false;
        for (float f : stream.hudViewProjection)
            if (f != 0.0f)
                return false;
        return true;
    }
    // Active: generation > 0, finite fogPlane with nonzero xyz length.
    if (stream.generation == 0)
        return false;
    double xyzLenSq = 0.0;
    for (int i = 0; i < 4; ++i) {
        if (!std::isfinite(stream.fogPlane[i]))
            return false;
        if (i < 3)
            xyzLenSq += static_cast<double>(stream.fogPlane[i]) * static_cast<double>(stream.fogPlane[i]);
    }
    if (xyzLenSq <= 0.0)
        return false;

    if (stream.draws.size() > 4096)
        return false;
    if (!validHudMatrix(stream))
        return false;

    uint32_t totalQuads = 0;
    uint32_t lastPhaseVal = 0; // 0 = no previous phase yet
    uint32_t lastOrdinalInPhase = 0;

    for (const Draw& d : stream.draws) {
        // Phase ascending 1..3
        uint32_t phaseVal = static_cast<uint32_t>(d.phase);
        if (phaseVal < 1u || phaseVal > 3u)
            return false;
        if (lastPhaseVal != 0 && phaseVal < lastPhaseVal)
            return false;

        // Ordinal < 65536, strictly increasing WITHIN own phase (gaps for nonparticles)
        if (d.ordinal >= 65536u)
            return false;
        if (phaseVal == lastPhaseVal) {
            if (d.ordinal <= lastOrdinalInPhase)
                return false;
            lastOrdinalInPhase = d.ordinal;
        } else {
            lastOrdinalInPhase = d.ordinal;
            lastPhaseVal = phaseVal;
        }

        // Phase 1: Add or AlphaAdd only; later: Alpha only
        uint32_t blendVal = static_cast<uint32_t>(d.blend);
        if (phaseVal == 1u) { // Additive
            if (blendVal != static_cast<uint32_t>(Blend::Add) &&
                blendVal != static_cast<uint32_t>(Blend::AlphaAdd))
                return false;
        } else { // Sorted or Distortion
            if (blendVal != static_cast<uint32_t>(Blend::Alpha))
                return false;
        }

        if (static_cast<uint32_t>(d.cull) > static_cast<uint32_t>(Cull::Front))
            return false;

        // Image non-null and validated (rehash passed through)
        if (!d.image)
            return false;
        if (!level_model_surface::validateImage(*d.image, rehash))
            return false;

        // Vertices: positive multiple of 4, <= 16384 quads/draw, <= 65536 total
        if (d.vertices.empty() || (d.vertices.size() % 4u) != 0u)
            return false;
        if (d.vertices.size() > 65536u)
            return false;
        uint32_t quads = static_cast<uint32_t>(d.vertices.size() / 4u);
        if (quads > 16384u)
            return false;
        totalQuads += quads;
        if (totalQuads > 65536u)
            return false;

        // Finite position and uv
        for (const Vertex& v : d.vertices) {
            for (float f : v.position) {
                if (!std::isfinite(f))
                    return false;
            }
            for (float f : v.uv) {
                if (!std::isfinite(f))
                    return false;
            }
        }
    }

    return true;
}

} // namespace level_particles
