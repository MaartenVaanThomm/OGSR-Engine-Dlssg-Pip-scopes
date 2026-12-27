#pragma once
// Portable, API-independent description of level textures (N4 M1): decoded DDS
// images, sampler parameters and the shared per-level material catalog.
// Self-contained (standard headers only). No D3D/DXGI/DirectXTex type appears
// here; the renderer-side loader maps decoded DirectXTex metadata onto these
// values and the native backend uploads from them. The catalog in instance()
// is level-lifetime shared metadata: materials indexed by shader id, texture
// names indexed by image id, ready only after a complete load.
// Hashes are FNV-1a 64-bit (offset basis 14695981039346656037) over raw
// tightly packed active bytes of all mips in sequence, excluding row padding;
// they print as 16 lowercase hex digits.
// Author: GLM-5.3-flash (T3 Code)

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace level_texture {

// R4 binds this image for a texture with no file (dx10Texture.cpp).
inline constexpr const char* kMissingTextureName = "ed\\ed_not_existing_texture";

// The file to load for a catalog name: the name itself, else R4's placeholder,
// else empty. exists(name) must be true when a file for that name is found.
template <class Exists>
std::string textureFileName(const std::string& name, Exists&& exists, bool& placeholder) {
    placeholder = false;
    if (exists(name.c_str()))
        return name;
    placeholder = exists(kMissingTextureName);
    return placeholder ? std::string(kMissingTextureName) : std::string();
}

// Own numbering (not an API enum); the loader maps decoded DXGI formats onto it.
enum class Format : uint32_t { BC1, BC1_SRGB, BC2, BC2_SRGB, BC3, BC3_SRGB, BC4, BC4_SNORM, BC5, BC5_SNORM, BC6H_UF16, BC6H_SF16, BC7, BC7_SRGB, RGBA8, RGBA8_SRGB, BGRA8, BGRA8_SRGB, BGRX8, BGRX8_SRGB, R8, RG8, A8, RGBA16F, Invalid };

constexpr uint32_t maxDimension = 16384;

struct Mip { uint32_t width = 0, height = 0; const uint8_t* data = nullptr; size_t rowPitch = 0, slicePitch = 0; };
struct Image { uint32_t id = 0, width = 0, height = 0; Format format = Format::Invalid; std::vector<Mip> mips; };
// smp_base fixed wrap xyz aniso min/mag/mip: anisotropy from r__tf_aniso [1..16],
// mip bias from r__tf_mipbias.
struct Sampler { uint32_t anisotropy = 1; float mipBias = 0.0f; };

struct Material { std::string family; std::vector<uint32_t> textures; };
struct Catalog { std::vector<Material> materials; std::vector<std::string> names; Sampler sampler; bool ready = false; };

inline Catalog& instance() {
    static Catalog s_catalog;
    return s_catalog;
}

namespace detail {

constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ULL;
constexpr uint64_t kFnvPrime = 1099511628211ULL;

struct Fnv1a64 {
    uint64_t state = kFnvOffsetBasis;

    void updateBytes(const void* data, size_t size) {
        if (size == 0) return;
        const uint8_t* bytes = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i) {
            state ^= static_cast<uint64_t>(bytes[i]);
            state *= kFnvPrime;
        }
    }
};

// Bytes per 4x4 block for block formats, bytes per pixel otherwise; 0 = Invalid.
inline uint32_t formatBlockBytes(Format format) {
    switch (format) {
    case Format::BC1:
    case Format::BC1_SRGB:
    case Format::BC4:
    case Format::BC4_SNORM: return 8;
    case Format::BC2:
    case Format::BC2_SRGB:
    case Format::BC3:
    case Format::BC3_SRGB:
    case Format::BC5:
    case Format::BC5_SNORM:
    case Format::BC6H_UF16:
    case Format::BC6H_SF16:
    case Format::BC7:
    case Format::BC7_SRGB: return 16;
    case Format::RGBA8:
    case Format::RGBA8_SRGB:
    case Format::BGRA8:
    case Format::BGRA8_SRGB:
    case Format::BGRX8:
    case Format::BGRX8_SRGB: return 4;
    case Format::R8:
    case Format::A8: return 1;
    case Format::RG8: return 2;
    case Format::RGBA16F: return 8;
    default: return 0;
    }
}

inline bool formatCompressed(Format format) {
    switch (format) {
    case Format::BC1:
    case Format::BC1_SRGB:
    case Format::BC2:
    case Format::BC2_SRGB:
    case Format::BC3:
    case Format::BC3_SRGB:
    case Format::BC4:
    case Format::BC4_SNORM:
    case Format::BC5:
    case Format::BC5_SNORM:
    case Format::BC6H_UF16:
    case Format::BC6H_SF16:
    case Format::BC7:
    case Format::BC7_SRGB: return true;
    default: return false;
    }
}

} // namespace detail

// Row span of one mip in bytes (blocks per row for block formats) and the row
// count. Rejects Invalid format and empty or oversized dimensions; outputs are
// written only on success.
inline bool layout(Format format, uint32_t width, uint32_t height, uint32_t& rowBytes, uint32_t& rows) {
    const uint32_t blockBytes = detail::formatBlockBytes(format);
    if (blockBytes == 0)
        return false;
    if (width == 0 || height == 0 || width > maxDimension || height > maxDimension)
        return false;
    if (detail::formatCompressed(format)) {
        rowBytes = ((width + 3u) / 4u) * blockBytes;
        rows = (height + 3u) / 4u;
    } else {
        rowBytes = width * blockBytes;
        rows = height;
    }
    return true;
}

// Validates shape (2D, one slice, nonzero, bounded, correct full or partial mip
// chain), pointers, pitches and overflow. Every mip is validated before any byte
// is read; outputs are written only on success. The hash and byte count cover
// the tightly packed active rows only, so caller-side row padding is excluded.
inline bool inspect(const Image& image, uint64_t& bytes, uint64_t& hash) {
    if (image.mips.empty())
        return false;
    uint64_t total = 0;
    uint32_t mipWidth = image.width;
    uint32_t mipHeight = image.height;
    for (size_t i = 0; i < image.mips.size(); ++i) {
        const Mip& m = image.mips[i];
        if (m.width != mipWidth || m.height != mipHeight)
            return false;
        uint32_t rowBytes = 0;
        uint32_t rows = 0;
        if (!layout(image.format, m.width, m.height, rowBytes, rows))
            return false;
        if (!m.data)
            return false;
        if (m.rowPitch < rowBytes)
            return false;
        // slicePitch must hold every row; the division-first bound keeps
        // rows * rowPitch <= slicePitch checkable without overflow.
        if (static_cast<uint64_t>(m.slicePitch) < rowBytes)
            return false;
        if (rows > 1 && static_cast<uint64_t>(m.rowPitch) >
                            (static_cast<uint64_t>(m.slicePitch) - rowBytes) / (rows - 1u))
            return false;
        const uint64_t rowSpan = static_cast<uint64_t>(rows) * rowBytes;
        if (rowSpan > UINT64_MAX - total)
            return false;
        total += rowSpan;
        if (mipWidth == 1 && mipHeight == 1 && i + 1 < image.mips.size())
            return false; // the chain stops at 1x1; a later entry is not a mip
        mipWidth = mipWidth > 1 ? mipWidth >> 1 : 1;
        mipHeight = mipHeight > 1 ? mipHeight >> 1 : 1;
    }

    detail::Fnv1a64 fnv;
    for (const Mip& m : image.mips) {
        uint32_t rowBytes = 0;
        uint32_t rows = 0;
        layout(image.format, m.width, m.height, rowBytes, rows); // infallible post-validation
        for (uint32_t row = 0; row < rows; ++row)
            fnv.updateBytes(m.data + static_cast<size_t>(row) * m.rowPitch, rowBytes);
    }
    bytes = total;
    hash = fnv.state;
    return true;
}

// Exact enum spelling.
inline const char* formatName(Format format) {
    static const char* const names[] = {"BC1", "BC1_SRGB", "BC2", "BC2_SRGB", "BC3", "BC3_SRGB", "BC4", "BC4_SNORM",
        "BC5", "BC5_SNORM", "BC6H_UF16", "BC6H_SF16", "BC7", "BC7_SRGB", "RGBA8", "RGBA8_SRGB", "BGRA8", "BGRA8_SRGB",
        "BGRX8", "BGRX8_SRGB", "R8", "RG8", "A8", "RGBA16F", "Invalid"};
    const uint32_t index = static_cast<uint32_t>(format);
    return index < sizeof(names) / sizeof(names[0]) ? names[index] : "Invalid";
}

} // namespace level_texture
