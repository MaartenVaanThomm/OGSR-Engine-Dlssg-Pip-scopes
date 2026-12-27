#pragma once
// N7 M1 deferred-only animated surface assets v1 (B). Portable, standalone
// standard C++20 header (standard library + level_texture.h only): decoded
// model-space surface images and fixed 32-byte animated vertices for the
// deferred path. No D3D/DXGI/DirectXTex/engine types appear here; the
// renderer-side resolver (worker G) maps decoded DDS metadata onto Image.
// Hashes are FNV-1a 64-bit over exact tight bytes, matching level_texture.
// Author: Muse Spark (Meta, T3 Code)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "level_texture.h"
#include "vk_ui_seq.h"
#include <memory>

namespace level_model_surface {

// Fixed 32-byte animated vertex: uv at byte 0, tangent at byte 8,
// binormal at byte 20. Zero tangent/binormal is permitted (the consumer
// falls back to the mesh normal).
struct Vertex {
    float uv[2]{};
    float tangent[3]{};
    float binormal[3]{};
};
static_assert(sizeof(Vertex) == 32, "level_model_surface::Vertex must be 32 bytes");
static_assert(offsetof(Vertex, uv) == 0, "uv must sit at byte 0");
static_assert(offsetof(Vertex, tangent) == 8, "tangent must sit at byte 8");
static_assert(offsetof(Vertex, binormal) == 20, "binormal must sit at byte 20");

// Full original replica in load order, including the progressive-mesh tail
// vertices: every vertex hashes, not just the leading window.
struct Geometry {
    std::uint64_t hash = 0;
    std::vector<Vertex> vertices{};
};

struct Image;

// A .seq texture: the frames R4 cycles through, in file order. Every frame is an ordinary
// image whose name ends in "@seq@<texture>", so a packet's frames of one sequence can be told
// apart from other images (Claude Sonnet 5.6).
struct Animation {
    vk_ui_seq::Sequence sequence{}; // sequence.frames.size() == images.size()
    std::vector<std::shared_ptr<const Image>> images{};
};
inline constexpr std::string_view kSequenceMark = "@seq@";
// The sequence a packed image name belongs to, or empty.
inline std::string_view sequenceOf(std::string_view name) {
    const auto at = name.find(kSequenceMark);
    return at == std::string_view::npos ? std::string_view{} : name.substr(at + kSequenceMark.size());
}

// The first packed image the model upload rejects as unreferenced, or count. An unreferenced
// image passes only as a frame of a sequence that has a referenced frame.
template <class NameAt, class Referenced>
std::size_t firstStrayImage(std::size_t count, NameAt nameAt, Referenced referenced) {
    for (std::size_t i = 0; i < count; ++i) {
        if (referenced(i))
            continue;
        const std::string_view group = sequenceOf(nameAt(i));
        bool drawn = false;
        for (std::size_t j = 0; j < count && !drawn && !group.empty(); ++j)
            drawn = referenced(j) && sequenceOf(nameAt(j)) == group;
        if (!drawn)
            return i;
    }
    return count;
}

// Tight mip0..last bytes in order, no row padding, no external pointers.
struct Image {
    std::string name{};
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t levels = 0;
    level_texture::Format format = level_texture::Format::Invalid;
    std::uint64_t hash = 0;
    std::vector<std::uint8_t> bytes{};
    std::shared_ptr<const Animation> animation{}; // set: a frame is packed in its place
};

inline constexpr std::uint32_t maxImages = 512;
inline constexpr std::uint32_t maxGeometries = 4096;
inline constexpr std::uint32_t maxVertices = 1048576;
inline constexpr std::uint64_t maxImageBytes = 128ULL << 20;
inline constexpr std::uint64_t maxTextureBytes = 768ULL << 20;
inline constexpr std::uint64_t maxGeometryBytes = 256ULL << 20;

namespace detail {

inline constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL; // 0xcbf29ce484222325
inline constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
inline constexpr std::size_t kMaxNameBytes = 255;
inline constexpr std::uint32_t kMaxDimension = 16384;
inline constexpr std::uint32_t kMaxLevels = 15;

inline bool finiteVertex(const Vertex& v) {
    for (float f : v.uv) {
        if (!std::isfinite(f))
            return false;
    }
    for (float f : v.tangent) {
        if (!std::isfinite(f))
            return false;
    }
    for (float f : v.binormal) {
        if (!std::isfinite(f))
            return false;
    }
    return true;
}

// FNV-1a64 over an explicit little-endian byte stream of the vertices:
// each float contributes its 4 IEEE-754 bytes low byte first, so the hash
// is exact on any host endianness. No allocation.
inline void hashFloatLe(float value, std::uint64_t& state) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    for (int b = 0; b < 4; ++b) {
        state ^= static_cast<std::uint64_t>((bits >> (8 * b)) & 0xFFu);
        state *= kFnvPrime;
    }
}

inline std::uint64_t hashVerticesLe(const Vertex* vertices, std::size_t count) {
    std::uint64_t state = kFnvOffsetBasis;
    static_assert(sizeof(Vertex) == 8 * sizeof(float), "Vertex must be 8 floats");
    for (std::size_t i = 0; i < count; ++i) {
        const Vertex& v = vertices[i];
        for (float f : v.uv)
            hashFloatLe(f, state);
        for (float f : v.tangent)
            hashFloatLe(f, state);
        for (float f : v.binormal)
            hashFloatLe(f, state);
    }
    return state;
}

// Tight byte total of the mip chain, or 0 when illegal. levels must name a
// prefix of the full chain down to 1x1: fewer levels than the full chain is
// a valid partial chain, more levels past 1x1 is rejected. Every mip's
// level_texture::layout must succeed; outputs are written only on success.
inline bool tightChainBytes(level_texture::Format format, std::uint32_t width, std::uint32_t height,
    std::uint32_t levels, std::uint64_t& total) {
    if (width < 1u || width > kMaxDimension || height < 1u || height > kMaxDimension)
        return false;
    if (levels < 1u || levels > kMaxLevels)
        return false;
    std::uint32_t w = width, h = height;
    std::uint64_t sum = 0;
    for (std::uint32_t i = 0; i < levels; ++i) {
        std::uint32_t rowBytes = 0, rows = 0;
        if (!level_texture::layout(format, w, h, rowBytes, rows))
            return false;
        const std::uint64_t mipBytes = static_cast<std::uint64_t>(rowBytes) * rows;
        if (mipBytes > maxImageBytes - sum)
            return false; // would exceed the exact tight max
        sum += mipBytes;
        if (w == 1u && h == 1u) {
            if (i + 1u < levels)
                return false; // extra levels past 1x1
            break;
        }
        w = w > 1u ? w >> 1 : 1u;
        h = h > 1u ? h >> 1 : 1u;
    }
    total = sum;
    return sum > 0u && sum <= maxImageBytes;
}

inline bool allowedFormat(level_texture::Format format) {
    switch (format) {
    case level_texture::Format::BC1:
    case level_texture::Format::BC2:
    case level_texture::Format::BC3:
    case level_texture::Format::RGBA8:
    case level_texture::Format::BGRA8:
    case level_texture::Format::BGRX8:
        return true;
    default:
        return false;
    }
}

} // namespace detail

// FNV-1a 64 over raw bytes, standard offset basis 0xcbf29ce484222325.
// Null with a zero length hashes the empty stream; null with a nonzero
// length is invalid and hashes to 0.
inline std::uint64_t hashBytes(const void* data, std::size_t size) {
    if (size == 0)
        return detail::kFnvOffsetBasis;
    if (data == nullptr)
        return 0;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::uint64_t state = detail::kFnvOffsetBasis;
    for (std::size_t i = 0; i < size; ++i) {
        state ^= static_cast<std::uint64_t>(bytes[i]);
        state *= detail::kFnvPrime;
    }
    return state;
}

// Normalized texture name shared with the renderer-side resolver (worker G,
// before VFS): 1..255 bytes, lowercase backslash-separated path, single
// extension already stripped. Rejects uppercase ASCII, '/', ':' and embedded
// NUL; spaces are allowed and bytes above 127 are opaque. Every
// backslash-separated segment must be nonempty and must not be "." or "..".
inline bool validName(std::string_view name) {
    if (name.empty() || name.size() > detail::kMaxNameBytes)
        return false;
    for (char ch : name) {
        const auto c = static_cast<unsigned char>(ch);
        if (c == '\0')
            return false;
        if (c == '/' || c == ':')
            return false;
        if (c >= 'A' && c <= 'Z')
            return false;
        if (c < 0x20u || c == 0x7Fu)
            return false; // C0 controls (incl. tab/newline) and DEL
    }
    // Segment scan: no empty, "." or ".." segments (covers leading,
// trailing and doubled backslashes).
    std::size_t begin = 0;
    while (true) {
        const std::size_t sep = name.find('\\', begin);
        const std::size_t len = (sep == std::string_view::npos) ? name.size() - begin : sep - begin;
        if (len == 0)
            return false;
        const std::string_view seg = name.substr(begin, len);
        if (seg == "." || seg == "..")
            return false;
        if (sep == std::string_view::npos)
            break;
        begin = sep + 1;
    }
    return true;
}

// Strict fail-closed geometry check. rehash recomputes the hash over the
// exact little-endian 32-byte vertex stream and requires it to match.
// Zero tangent/binormal passes (mesh-normal fallback). No allocation,
// no hidden state.
inline bool validateGeometry(const Geometry& geometry, bool rehash) {
    if (geometry.vertices.empty() || geometry.vertices.size() > maxVertices)
        return false;
    if (static_cast<std::uint64_t>(geometry.vertices.size()) * sizeof(Vertex) > maxGeometryBytes)
        return false;
    for (const Vertex& v : geometry.vertices) {
        if (!detail::finiteVertex(v))
            return false;
    }
    if (geometry.hash == 0u)
        return false;
    if (rehash) {
        if (detail::hashVerticesLe(geometry.vertices.data(), geometry.vertices.size()) != geometry.hash)
            return false;
    }
    return true;
}

// Strict fail-closed image check. rehash recomputes the FNV-1a64 hash over
// the tight bytes and requires it to match (same hash as
// level_texture::inspect over the same tight rows).
inline bool validateImage(const Image& image, bool rehash) {
    if (!validName(image.name))
        return false;
    if (!detail::allowedFormat(image.format))
        return false;
    std::uint64_t expected = 0;
    if (!detail::tightChainBytes(image.format, image.width, image.height, image.levels, expected))
        return false;
    if (image.bytes.size() != static_cast<std::size_t>(expected))
        return false;
    if (image.hash == 0u)
        return false;
    if (rehash) {
        if (hashBytes(image.bytes.data(), image.bytes.size()) != image.hash)
            return false;
    }
    return true;
}

} // namespace level_model_surface
