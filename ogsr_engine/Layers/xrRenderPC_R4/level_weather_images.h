#pragma once
// N7 M1 worker G: CPU sky/cloud image resolver for the portable weather
// stream (Include/level_weather.h, worker B). Included from R4 engine
// translation units after the PCH (stdafx.h / r4.h); never before it: FS,
// IReader and string_path come from the engine PCH like level_ui_images.h.
//
// resolve(name, cube) looks up the logical texture name through the same
// engine FS roots and the same normalization as level_texture_loader.h
// (ASCII lowercase, separators kept, trailing ".dds" stripped) and decodes
// the DDS with the same DirectXTex call as CRender::texture_load. No GPU,
// texture or WIC work anywhere: this is CPU only.
//
// Only the five typeless-free UNORM formats of level_weather::Format are
// accepted (BC1/BC2/BC3_UNORM, R8G8B8A8_UNORM, B8G8R8A8_UNORM); every other
// format, including every _SRGB spelling, fails closed. No conversion or
// decompression is ever applied: mip0 bytes move row by row from the
// DirectX::ScratchImage into the tight level_weather::Image layout (cube
// faces +X,-X,+Y,-Y,+Z,-Z in DDS file order, no flipping).
//
// Decode order is metadata first: the raw file is capped at 128 MiB + 148 B
// of DDS header before any decode, then GetMetadataFromDDSMemory gates
// dimensions, arrays, mips, format and cube-vs-2D before LoadFromDDSMemory
// runs, then per-face pitches/dimensions are checked against ComputePitch
// before the single tight allocation. OGSR DDS files may contain additional
// mips. Only mip zero goes into the weather packet. GPT-6.3 Astra (Codex).
// The FNV-1a64 hash covers the raw tight bytes only; validateImage(true)
// is the last gate, so the returned image always rehashes clean.
//
// State is a shared static inline cache keyed by normalized name and cube
// (64 entries, 256 MiB of tight bytes combined, no single image above
// 128 MiB). Room is made by evicting the least recently used image no view holds
// (level_image_cache.h, from the Vulkan branch's 7fb16cbf3); if the images in use
// leave none, resolve() returns nullptr and resolveSlot() keeps the slot's last
// image; clouds with no last image stay off (resolveClouds). A refused file is not
// read again until there is room for it. No default image. clear() drops everything on load/unload/failure.
// Author: Muse Spark (Meta, T3 Code)

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXTex.h>

#include "../../Include/level_image_cache.h"
#include "../../Include/level_weather.h"

namespace level_weather_images {

constexpr std::size_t maxEntries = 64;
constexpr std::uint64_t maxTotalBytes = std::uint64_t(256) * 1024 * 1024;
constexpr std::uint64_t maxImageBytes = std::uint64_t(128) * 1024 * 1024;
// Largest raw DDS accepted before any decode: 128 MiB of payload plus the
// 4 B magic, the 124 B DDS header and the 20 B DX10 extension.
constexpr std::size_t maxRawBytes = std::size_t(maxImageBytes) + 148;
constexpr std::uint32_t maxEdge = 4096;

struct Key {
    std::string name;
    bool cube = false;
    bool operator==(const Key& other) const noexcept { return cube == other.cube && name == other.name; }
};

struct KeyHash {
    std::size_t operator()(const Key& key) const noexcept {
        std::size_t h = std::hash<std::string>{}(key.name);
        return key.cube ? (h ^ std::size_t(0x9e3779b9u)) : h;
    }
};

struct State {
    level_image_cache::Cache<Key, level_weather::Image, KeyHash> cache{maxEntries, maxTotalBytes};
    std::shared_ptr<const level_weather::Image> last[4];
    std::shared_ptr<const level_weather::Image> lastClouds[2];
    unsigned logged = 0;
};

inline State& state() {
    static State s;
    return s;
}

// Same normalization as level_texture_loader.h: ASCII case fold, separators
// kept, one trailing ".dds" stripped.
inline std::string normalizeName(const char* begin, const char* end) {
    std::string name;
    name.reserve(static_cast<std::size_t>(end - begin));
    for (const char* p = begin; p != end; ++p) {
        const char c = *p;
        name.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".dds") == 0)
        name.resize(name.size() - 4);
    return name;
}

inline std::string normalizeName(const char* text) {
    return normalizeName(text, text + std::strlen(text));
}

// The five contract formats, typeless-free UNORM only. Any other DXGI
// format (sRGB spellings included) maps to null and fails closed.
inline bool mapFormat(DXGI_FORMAT format, level_weather::Format& out) {
    using level_weather::Format;
    switch (format) {
    case DXGI_FORMAT_BC1_UNORM: out = Format::BC1; return true;
    case DXGI_FORMAT_BC3_UNORM: out = Format::BC3; return true;
    case DXGI_FORMAT_B8G8R8A8_UNORM: out = Format::BGRA8; return true;
    case DXGI_FORMAT_R8G8B8A8_UNORM: out = Format::RGBA8; return true;
    case DXGI_FORMAT_BC2_UNORM: out = Format::BC2; return true;
    default: return false;
    }
}

// Decode one raw DDS file into the tight level_weather image. Metadata is
// fully gated before LoadFromDDSMemory runs, and the tight allocation
// happens only after every face pitch checks out. No conversion.
inline bool decodeDds(const std::uint8_t* data, std::size_t size, bool cube, const std::string& name,
    level_weather::Image& out) {
    if (!data || size == 0 || size > maxRawBytes)
        return false;

    DirectX::TexMetadata meta{};
    if (FAILED(DirectX::GetMetadataFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, meta)))
        return false;

    level_weather::Format format{};
    if (!mapFormat(meta.format, format))
        return false;
    if (meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || meta.depth != 1)
        return false;
    const std::size_t faces = cube ? 6u : 1u;
    if (cube != meta.IsCubemap() || meta.arraySize != faces)
        return false;
    if (meta.width != meta.height || meta.width < 1 || meta.width > maxEdge)
        return false;
    std::size_t levels = 1;
    for (auto edge = meta.width; edge > 1; edge >>= 1)
        ++levels;
    if (meta.mipLevels == 0 || meta.mipLevels > levels)
        return false;
    const std::size_t edge = meta.width;
    const bool compressed =
        format == level_weather::Format::BC1 || format == level_weather::Format::BC2 ||
        format == level_weather::Format::BC3;
    if (compressed && (edge % 4u) != 0u)
        return false;

    // Tight mip0 footprint, checked before any allocation; mirrors the
    // contract's tightByteCount so validateImage(true) below must agree.
    std::size_t tight = 0;
    if (compressed) {
        const std::size_t blocks = (edge / 4u) * (edge / 4u);
        tight = blocks * (format == level_weather::Format::BC1 ? 8u : 16u);
    } else {
        tight = edge * edge * 4u;
    }
    tight *= faces;
    if (tight == 0 || tight > maxImageBytes)
        return false;

    DirectX::ScratchImage scratch{};
    if (FAILED(DirectX::LoadFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, nullptr, scratch)))
        return false;
    if (scratch.GetImageCount() != faces * meta.mipLevels)
        return false;

    std::size_t expRow = 0, expSlice = 0;
    if (FAILED(DirectX::ComputePitch(meta.format, edge, edge, expRow, expSlice)))
        return false;
    if (expSlice * faces != tight)
        return false;
    const std::size_t rows = compressed ? (edge / 4u) : edge;

    out.bytes.resize(tight);
    std::uint8_t* dst = out.bytes.data();
    for (std::size_t item = 0; item < faces; ++item) {
        const DirectX::Image* img = scratch.GetImage(0, item, 0);
        if (!img || !img->pixels || img->width != edge || img->height != edge)
            return false;
        if (img->rowPitch < expRow || img->slicePitch < expSlice)
            return false;
        for (std::size_t r = 0; r < rows; ++r)
            std::memcpy(dst + r * expRow, img->pixels + r * img->rowPitch, expRow);
        dst += expSlice;
    }

    out.name = name;
    out.format = format;
    out.size = static_cast<std::uint32_t>(edge);
    out.cube = cube;
    out.hash = level_weather::hashBytes(out.bytes.data(), out.bytes.size());
    if (out.hash == 0)
        return false;
    return level_weather::validateImage(out, true);
}

// Resolve a logical sky/cloud texture to a shared immutable image. The VFS
// roots and order match level_texture_loader.h; anything missing, invalid
// or over the cache bounds returns nullptr, never a substitute.
inline std::shared_ptr<const level_weather::Image> resolve(const char* name, bool cube, bool* full = nullptr, bool* fresh = nullptr) {
    if (!name || !*name)
        return nullptr;
    const std::string key = normalizeName(name);
    if (key.empty() || key.size() > 255)
        return nullptr;

    State& s = state();
    const auto load = [&](level_weather::Image& image, std::uint64_t& bytes) -> bool {
        string_path path{};
        if (!FS.exist(path, "$level$", key.c_str(), ".dds") &&
            !FS.exist(path, "$game_saves$", key.c_str(), ".dds") &&
            !FS.exist(path, "$game_textures$", key.c_str(), ".dds")) {
            Msg("LEVELWEATHER missing %.200s", key.c_str());
            return false;
        }
        IReader* file = FS.r_open(path);
        if (!file)
            return false;

        const bool ok = decodeDds(reinterpret_cast<const std::uint8_t*>(file->pointer()),
            static_cast<std::size_t>(file->length()), cube, key, image);
        if (!ok) {
            DirectX::TexMetadata meta{};
            DirectX::GetMetadataFromDDSMemory(reinterpret_cast<const std::uint8_t*>(file->pointer()),
                static_cast<std::size_t>(file->length()), DirectX::DDS_FLAGS_PERMISSIVE, meta);
            Msg("LEVELWEATHER invalid %.200s %zux%zu mips=%zu format=%u faces=%zu", key.c_str(),
                meta.width, meta.height, meta.mipLevels, static_cast<unsigned>(meta.format), meta.arraySize);
        }
        FS.r_close(file);
        if (!ok)
            return false;
        bytes = image.bytes.size();
        return true;
    };
    return s.cache.resolve(Key{key, cube}, load, full, fresh);
}

// One rejection row per refused load, at most 32 per level.
inline void logFull(const char* name, const char* kept) {
    if (state().logged < 32) {
        ++state().logged;
        Msg("R5OMIT %u weather_image_cache_full kept=%s name=%.200s", Device.dwFrame, kept, name);
    }
}

// resolve() for one of the sky and environment view slots. With every cached image in use the slot
// keeps its last image and the scene goes on; a missing or invalid file still returns nullptr.
inline std::shared_ptr<const level_weather::Image> resolveSlot(std::size_t slot, const char* name, bool cube) {
    bool full = false, fresh = false;
    auto image = resolve(name, cube, &full, &fresh);
    auto kept = level_image_cache::keepLast(state().last[slot], std::move(image), full);
    if (fresh)
        logFull(name, kept ? "last" : "none");
    return kept;
}

// The two cloud slots (4, 5). off = no room and nothing to keep: the view draws without clouds.
inline bool resolveClouds(const char* const (&names)[2], std::shared_ptr<const level_weather::Image> (&out)[2], bool& off) {
    return level_image_cache::optionalPair(state().lastClouds, out,
        [&](int i, bool& full) {
            bool fresh = false;
            auto image = resolve(names[i], false, &full, &fresh);
            if (fresh)
                logFull(names[i], state().lastClouds[i] ? "last" : "clouds_off");
            return image;
        },
        off);
}

// Called by worker D on level load/unload/failure.
inline void clear() { state() = State{}; }

} // namespace level_weather_images
