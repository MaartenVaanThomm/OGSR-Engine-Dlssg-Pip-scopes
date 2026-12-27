#pragma once
// N7 M1 native weather slice 1, contract v1 (B). Standalone standard C++20
// header (C++ standard library only): no D3D/DXGI/Vulkan/engine types appear
// here and level_view.h is NOT included by this header. level_view.h includes
// this header instead and appends one level_weather::Stream weather{} at the
// end of level_view::View, so the producer, both render adapters and the
// observer validate the same words. Additive only: every earlier mode keeps
// its exact previous bytes. CPU packets from real per-view data only; no
// imported GPU pixels and no private shader text. No sun disc, lens flares
// or rain in this slice; environment lighting enters only as the two ambient
// cube images on Stream.
// Author: Muse Spark (Meta, T3 Code)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace level_weather {

enum class Format : std::uint32_t { BC1 = 1, BC3 = 2, BGRA8 = 3, RGBA8 = 4, BC2 = 5 };

// Tightly packed untagged texels. Cube array faces +X,-X,+Y,-Y,+Z,-Z,
// no flipping. size is the square edge in texels (1..4096). bytes is mip0 only
// and hash covers it only (FNV-1a64, see hashBytes). The further levels of the
// file, if it has any, are in mips: face by face, level 1..extraLevels each.
struct Image {
    std::string name{};
    Format format{};
    std::uint32_t size = 0;
    bool cube = false;
    std::uint64_t hash = 0;
    std::vector<std::uint8_t> bytes{};
    std::uint32_t extraLevels = 0;
    std::vector<std::uint8_t> mips{};
};

// 24 bytes: position is the hbox corner, direction is the sky texcoord
// (zero for clouds).
struct Vertex {
    float position[3]{};
    float direction[3]{};
};
static_assert(sizeof(Vertex) == 24, "level_weather::Vertex must be 24 bytes");

// WVP holds row vectors. color is the numeric 0xAARRGGBB word.
struct Layer {
    float wvp[16]{};
    std::uint32_t color = 0;
    std::shared_ptr<const Image> images[2]{};
    std::vector<Vertex> vertices{};
    std::vector<std::uint16_t> indices{};
};

// time is Device.fTimeGlobal seconds. wind is packed the same as the R4 C0
// 0xAARRGGBB word.
struct Stream {
    bool active = false;
    bool clouds = false;
    std::uint32_t generation = 0;
    float time = 0;
    std::uint32_t wind = 0;
    Layer sky{};
    Layer dome{};
    // Ambient environment cubes from the small env textures (R4 combine
    // binding), resolved independently of sky. Present on every active view,
    // with or without clouds; null on disabled streams.
    std::shared_ptr<const Image> environment[2]{};
};

namespace detail {

inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL; // 0xcbf29ce484222325
inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
inline constexpr std::size_t kMaxNameBytes = 255;
inline constexpr std::uint32_t kMaxEdge = 4096;
inline constexpr std::size_t kMaxImageBytes = 134217728ULL; // 128 MiB

inline bool finite3(const float v[3]) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

inline bool finite16(const float m[16]) {
    for (std::uint32_t i = 0; i < 16u; ++i) {
        if (!std::isfinite(m[i]))
            return false;
    }
    return true;
}

// Expected tight mip0 byte count for the image's own format/edge/cube flags;
// 0 when the combination is illegal (bad format, edge out of range, BC edge
// not a multiple of 4, or overflow).
inline std::size_t tightByteCount(Format format, std::uint32_t edge, bool cube) {
    if (edge < 1u || edge > kMaxEdge)
        return 0;
    std::size_t pixels = 0;
    switch (format) {
    case Format::BC1:
    case Format::BC2:
    case Format::BC3: {
        if ((edge % 4u) != 0u)
            return 0;
        const std::size_t blocks = static_cast<std::size_t>(edge / 4u) * static_cast<std::size_t>(edge / 4u);
        const std::size_t blockBytes = (format == Format::BC1) ? 8u : 16u;
        pixels = blocks * blockBytes;
        break;
    }
    case Format::BGRA8:
    case Format::RGBA8:
        pixels = static_cast<std::size_t>(edge) * static_cast<std::size_t>(edge) * 4u;
        break;
    default:
        return 0;
    }
    if (cube)
        pixels *= 6u;
    return pixels;
}

// Tight byte count of levels 1..extraLevels of all faces; 0 for none. Block
// formats round every level up to whole blocks. SIZE_MAX when the chain is
// longer than the image allows.
inline std::size_t extraByteCount(Format format, std::uint32_t edge, bool cube, std::uint32_t extraLevels) {
    if (extraLevels == 0u)
        return 0;
    if (tightByteCount(format, edge, cube) == 0u)
        return SIZE_MAX;
    const bool compressed = format == Format::BC1 || format == Format::BC2 || format == Format::BC3;
    std::size_t total = 0;
    for (std::uint32_t level = 1; level <= extraLevels; ++level) {
        if (level >= 32u || (edge >> level) == 0u)
            return SIZE_MAX;
        const std::size_t side = edge >> level;
        const std::size_t blocks = (side + 3u) / 4u;
        total += compressed ? blocks * blocks * (format == Format::BC1 ? 8u : 16u) : side * side * 4u;
    }
    return total * (cube ? 6u : 1u);
}

inline bool layerImagesEmpty(const Layer& layer) {
    return !layer.images[0] && !layer.images[1];
}

inline bool layerGeometryEmpty(const Layer& layer) {
    return layer.vertices.empty() && layer.indices.empty();
}

} // namespace detail

// FNV-1a 64 over raw bytes only, standard offset basis 0xcbf29ce484222325.
// A null pointer is valid only with a zero length.
inline std::uint64_t hashBytes(const std::uint8_t* data, std::size_t size) {
    std::uint64_t state = detail::kFnvOffsetBasis;
    if (size == 0)
        return state;
    for (std::size_t i = 0; i < size; ++i) {
        state ^= static_cast<std::uint64_t>(data[i]);
        state *= detail::kFnvPrime;
    }
    return state;
}

// Strict fail-closed image check. rehash recomputes the hash over the raw
// bytes and requires it to match; sampled views must pass rehash=true.
// Pointers are never identity: identical image pointers are validated by
// content in validate(), not here.
inline bool validateImage(const Image& image, bool rehash) {
    if (image.name.empty() || image.name.size() > detail::kMaxNameBytes)
        return false;
    if (image.name.find('\0') != std::string::npos)
        return false;
    const std::size_t expected = detail::tightByteCount(image.format, image.size, image.cube);
    if (expected == 0)
        return false;
    if (expected > detail::kMaxImageBytes)
        return false;
    if (image.bytes.size() != expected)
        return false;
    const std::size_t extra = detail::extraByteCount(image.format, image.size, image.cube, image.extraLevels);
    if (extra == SIZE_MAX || image.mips.size() != extra || expected + extra > detail::kMaxImageBytes)
        return false;
    if (image.hash == 0u)
        return false;
    if (rehash) {
        if (hashBytes(image.bytes.data(), image.bytes.size()) != image.hash)
            return false;
    }
    return true;
}

// Strict fail-closed stream check; rehash=true on sampled views forwards to
// validateImage, including for the environment cubes. Disabled streams are
// valid exactly with generation 0, !clouds, time == wind == 0, both layers
// empty (no vertices/indices or images; color and WVP words are unchecked)
// and both environment pointers null. Active streams require a positive
// generation, finite nonnegative time, finite matrices and vertices, a
// 12-vertex / 60-index sky with nonzero-length sky directions and real
// validated cube images, plus two real validated environment cube images
// (clouds or not; sharing one pointer is allowed). With clouds=false the dome
// must be empty and wind 0; with clouds=true the dome carries 3..65535
// vertices with zero directions and position.y >= 0, 3..393216 indices (a
// multiple of 3) and validated 2D images. Both layers require every index in
// bounds; identical image pointers are allowed.
inline bool validate(const Stream& s, bool rehash = false) {
    if (!s.active) {
        if (s.generation != 0u || s.clouds)
            return false;
        if (!(s.time == 0.0f) || s.wind != 0u)
            return false;
        if (!detail::layerGeometryEmpty(s.sky) || !detail::layerImagesEmpty(s.sky))
            return false;
        if (!detail::layerGeometryEmpty(s.dome) || !detail::layerImagesEmpty(s.dome))
            return false;
        if (s.environment[0] || s.environment[1])
            return false;
        return true;
    }
    if (s.generation == 0u)
        return false;
    if (!std::isfinite(s.time) || !(s.time >= 0.0f))
        return false;
    if (!detail::finite16(s.sky.wvp) || !detail::finite16(s.dome.wvp))
        return false;
    // Sky: fixed hbox, nonzero-length directions, validated cube images.
    if (s.sky.vertices.size() != 12u || s.sky.indices.size() != 60u)
        return false;
    for (const Vertex& v : s.sky.vertices) {
        if (!detail::finite3(v.position) || !detail::finite3(v.direction))
            return false;
        const double x = v.direction[0], y = v.direction[1], z = v.direction[2];
        if (!(x * x + y * y + z * z > 0.0))
            return false;
    }
    for (std::uint16_t index : s.sky.indices) {
        if (index >= s.sky.vertices.size())
            return false;
    }
    for (const std::shared_ptr<const Image>& image : s.sky.images) {
        if (!image || !image->cube || !validateImage(*image, rehash))
            return false;
    }
    // Environment: both cubes valid on every active view, clouds or not.
    // Pointers are never identity: sharing one pointer is validated by
    // content, not rejected.
    for (const std::shared_ptr<const Image>& image : s.environment) {
        if (!image || !image->cube || !validateImage(*image, rehash))
            return false;
    }
    if (!s.clouds) {
        if (s.wind != 0u)
            return false;
        if (!detail::layerGeometryEmpty(s.dome) || !detail::layerImagesEmpty(s.dome))
            return false;
        return true;
    }
    // Clouds: dome ranges, zero directions, above-horizon positions, 2D images.
    if (s.dome.vertices.size() < 3u || s.dome.vertices.size() > 65535u)
        return false;
    if (s.dome.indices.size() < 3u || s.dome.indices.size() > 393216u || (s.dome.indices.size() % 3u) != 0u)
        return false;
    for (const Vertex& v : s.dome.vertices) {
        if (!detail::finite3(v.position) || !detail::finite3(v.direction))
            return false;
        if (!(v.direction[0] == 0.0f && v.direction[1] == 0.0f && v.direction[2] == 0.0f))
            return false;
        if (!(v.position[1] >= 0.0f))
            return false;
    }
    for (std::uint16_t index : s.dome.indices) {
        if (index >= s.dome.vertices.size())
            return false;
    }
    for (const std::shared_ptr<const Image>& image : s.dome.images) {
        if (!image || image->cube || !validateImage(*image, rehash))
            return false;
    }
    return true;
}

} // namespace level_weather
