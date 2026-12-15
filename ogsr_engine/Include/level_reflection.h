#pragma once
// N7 M4 transparent reflection cubes v1 (B). Portable, standalone standard
// C++20 header (standard library + level_texture.h + level_model_assets.h
// only): six-face cube-map images for cheap transparent reflections. No
// D3D/DXGI/DirectXTex/engine types appear here; the renderer-side resolver
// (worker G, level_reflection_images.h) maps decoded DDS cube metadata onto
// Cube. Hashes are FNV-1a 64-bit over the exact mip-major tight bytes (all
// six faces at each mip, in increasing mip order),
// matching level_model_surface::hashBytes.
// Author: Muse Spark (Meta, T3 Code)

#include <cstdint>
#include <string>
#include <vector>

#include "level_model_assets.h"
#include "level_texture.h"

namespace level_reflection {

// Mip-major tight bytes: mip 0 of faces +X, -X, +Y, -Y, +Z, -Z (DirectX
// cube order), then mip 1 of the six faces, and so on (all six faces at each
// mip, in increasing mip order). Every face holds the
// same square mip prefix; levels names a prefix of the full edge x edge
// chain down to 1x1 (fewer levels than the full chain is a valid partial
// chain, anything past 1x1 is rejected).
struct Cube {
    std::string name{};
    std::uint32_t edge = 0;
    std::uint32_t levels = 0;
    level_texture::Format format = level_texture::Format::Invalid;
    std::uint64_t hash = 0;
    std::vector<std::uint8_t> bytes{};
};

inline constexpr std::uint32_t maxEdge = 4096;
inline constexpr std::uint32_t maxLevels = 13; // full chain of a 4096 edge
inline constexpr std::uint32_t maxCubes = 32;
inline constexpr std::uint64_t maxCubeBytes = level_model_surface::maxImageBytes; // 128 MiB, all six faces
inline constexpr std::uint64_t maxCacheBytes = 256ULL << 20;
inline constexpr std::size_t kFaceCount = 6;

inline bool validate(const Cube& cube, bool rehash) noexcept {
    try {
        if (!level_model_surface::validName(cube.name))
            return false;
        if (!level_model_surface::detail::allowedFormat(cube.format))
            return false;
        if (cube.edge < 1u || cube.edge > maxEdge)
            return false;
        // Block-compressed faces need whole 4x4 blocks at the top mip.
        switch (cube.format) {
        case level_texture::Format::BC1:
        case level_texture::Format::BC2:
        case level_texture::Format::BC3:
            if (cube.edge % 4u != 0u)
                return false;
            break;
        default:
            break;
        }
        if (cube.levels < 1u || cube.levels > maxLevels)
            return false;
        std::uint64_t perFace = 0;
        if (!level_model_surface::detail::tightChainBytes(
                cube.format, cube.edge, cube.edge, cube.levels, perFace))
            return false;
        if (perFace == 0u || perFace > maxCubeBytes / kFaceCount)
            return false; // six faces must still fit the 128 MiB total
        const std::uint64_t total = perFace * kFaceCount;
        if (cube.bytes.size() != static_cast<std::size_t>(total))
            return false;
        if (cube.hash == 0u)
            return false;
        if (rehash) {
            if (level_model_surface::hashBytes(cube.bytes.data(), cube.bytes.size()) != cube.hash)
                return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace level_reflection
