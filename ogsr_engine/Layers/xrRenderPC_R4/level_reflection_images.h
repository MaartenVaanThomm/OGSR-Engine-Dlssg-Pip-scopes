#pragma once
// N7 M4 worker G: CPU DDS resolver for the transparent reflection cubes
// (Include/level_reflection.h, worker B). Included from R4 engine
// translation units after the PCH (stdafx.h / r4.h); never before it: FS,
// IReader and string_path come from the engine PCH like level_ui_images.h.
// Only level_reflection.h (portable, std + level_texture.h +
// level_model_assets.h) and DirectXTex.h are included here: never
// level_texture_loader.h or any bridge, so this header stays acyclic from
// r__dsgraph_render.cpp and level_live_bridge.h.
//
// resolve(name) looks up one logical cube name through the same engine
// FS roots in the same order as level_texture_loader.h ($level$,
// $game_saves$, $game_textures$) and decodes the DDS with the same
// DirectXTex call as CRender::texture_load. No GPU, texture, WIC, upload or
// readback work anywhere: this is CPU only, single render thread, per level.
//
// Names are normalized before the VFS (ASCII lowercase, '/' folded to '\',
// one trailing ".dds" stripped) and gated by the shared portable validator
// level_model_surface::validName, so empty, null, malformed and traversal
// names return nullptr before any FS call. Missing files decode to nullptr
// with no fallback and no state change.
//
// Decode is metadata first: the raw file is capped at 128 MiB + 148 B of DDS
// header before any decode, then GetMetadataFromDDSMemory gates the edge,
// mip count, format and cube shape (Texture2D, exactly six faces with the
// cube flag, square, depth 1) before LoadFromDDSMemory runs, and the tight
// byte sum of every mip of every face (level_texture::layout, no extra
// levels past 1x1, six faces inside the 128 MiB total) is computed before
// any allocation. After the load the decoded metadata must repeat the
// declared chain exactly, and every face of every mip is fetched with
// GetImage(mip, face, 0) in DirectX cube order (+X, -X, +Y, -Y, +Z, -Z),
// checked for exact dimensions, format and pitches (one face at a time
// through level_texture::inspect), then copied mip-major (all six faces at
// each mip, in increasing mip order) with tight rows and no conversion.
// The FNV-1a64 hash must match the stored bytes and
// validate(cube, true) is the last gate. Only the six UNORM non-sRGB
// formats of the portable contract are accepted (BC1/BC2/BC3, R8G8B8A8,
// B8G8R8A8, B8G8R8X8); every other format, array, volume, non-cube and
// sRGB spelling fails closed.
//
// State is a shared static inline cache keyed by normalized name, holding
// immutable cubes until clear: at most level_reflection::maxCubes entries
// across level_reflection::maxCacheBytes, no eviction, lookup before cap,
// no state change on failure. clear() drops everything at level unload and
// on poisoned runs.
// Author: Muse Spark (Meta, T3 Code)

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXTex.h>

#include "../../Include/level_reflection.h"

namespace level_reflection_images {

// Largest raw DDS accepted before any decode: 128 MiB of payload plus the
// 4 B magic, the 124 B DDS header and the 20 B DX10 extension.
inline constexpr std::size_t maxRawBytes =
    static_cast<std::size_t>(level_reflection::maxCubeBytes) + 148;

struct State {
    std::unordered_map<std::string, std::shared_ptr<const level_reflection::Cube>> cache;
    std::uint64_t bytes = 0;
};

inline State& state() {
    static State s;
    return s;
}

// Same normalization as level_texture_loader.h, plus '/' folded to '\' so
// the shared portable validator (backslash separators only) accepts VFS
// spellings: ASCII case fold, one trailing ".dds" stripped.
inline std::string normalizeName(const char* begin, const char* end) {
    std::string name;
    name.reserve(static_cast<std::size_t>(end - begin));
    for (const char* p = begin; p != end; ++p) {
        char c = *p;
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
        else if (c == '/')
            c = '\\';
        name.push_back(c);
    }
    if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".dds") == 0)
        name.resize(name.size() - 4);
    return name;
}

inline std::string normalizeName(const char* text) {
    return normalizeName(text, text + std::strlen(text));
}

// The six contract formats, typeless-free UNORM only. Any other DXGI format
// (sRGB spellings included) maps to false and fails closed.
inline bool mapFormat(DXGI_FORMAT format, level_texture::Format& out) {
    using level_texture::Format;
    switch (format) {
    case DXGI_FORMAT_BC1_UNORM: out = Format::BC1; return true;
    case DXGI_FORMAT_BC2_UNORM: out = Format::BC2; return true;
    case DXGI_FORMAT_BC3_UNORM: out = Format::BC3; return true;
    case DXGI_FORMAT_R8G8B8A8_UNORM: out = Format::RGBA8; return true;
    case DXGI_FORMAT_B8G8R8A8_UNORM: out = Format::BGRA8; return true;
    case DXGI_FORMAT_B8G8R8X8_UNORM: out = Format::BGRX8; return true;
    default: return false;
    }
}

// Decode one raw cube DDS file into the portable mip-major cube (all six
// faces at each mip, in increasing mip order). Metadata
// is fully gated before LoadFromDDSMemory runs, and the tight allocation
// happens only after every decoded face mip checks out. No conversion.
inline bool decodeDds(const std::uint8_t* data, std::size_t size, const std::string& key,
    level_reflection::Cube& out) {
    if (!data || size == 0 || size > maxRawBytes)
        return false;

    DirectX::TexMetadata meta{};
    if (FAILED(DirectX::GetMetadataFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, meta)))
        return false;

    level_texture::Format format = level_texture::Format::Invalid;
    if (!mapFormat(meta.format, format))
        return false;
    if (meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D)
        return false;
    if (meta.arraySize != level_reflection::kFaceCount)
        return false;
    if ((meta.miscFlags & DirectX::TEX_MISC_TEXTURECUBE) == 0)
        return false;
    if (meta.depth != 1)
        return false;
    if (meta.width != meta.height)
        return false;
    if (meta.width < 1 || meta.width > level_reflection::maxEdge)
        return false;
    switch (format) {
    case level_texture::Format::BC1:
    case level_texture::Format::BC2:
    case level_texture::Format::BC3:
        if ((meta.width % 4) != 0)
            return false;
        break;
    default:
        break;
    }
    if (meta.mipLevels < 1 || meta.mipLevels > level_reflection::maxLevels)
        return false;

    // Tight byte total of one face over the declared chain, before any
    // allocation; mirrors the portable validate rule (partial chains
    // allowed, nothing past 1x1). Every mip's level_texture::layout must
    // succeed, and six faces must still fit the 128 MiB cube total.
    const std::uint32_t edge = static_cast<std::uint32_t>(meta.width);
    std::uint64_t perFace = 0;
    {
        std::uint32_t w = edge;
        for (std::uint32_t i = 0; i < meta.mipLevels; ++i) {
            std::uint32_t rowBytes = 0, rows = 0;
            if (!level_texture::layout(format, w, w, rowBytes, rows))
                return false;
            const std::uint64_t mipBytes = static_cast<std::uint64_t>(rowBytes) * rows;
            if (mipBytes > level_reflection::maxCubeBytes - perFace)
                return false; // would exceed the exact tight max
            perFace += mipBytes;
            if (w == 1u) {
                if (i + 1u < meta.mipLevels)
                    return false; // extra levels past 1x1
                break;
            }
            w >>= 1;
        }
    }
    if (perFace == 0 || perFace > level_reflection::maxCubeBytes / level_reflection::kFaceCount)
        return false;
    const std::uint64_t total = perFace * level_reflection::kFaceCount;

    DirectX::ScratchImage scratch{};
    if (FAILED(DirectX::LoadFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, nullptr, scratch)))
        return false;
    if (scratch.GetImageCount() != static_cast<std::size_t>(meta.mipLevels) * level_reflection::kFaceCount)
        return false;

    // Decoded metadata must repeat the declared chain exactly.
    const DirectX::TexMetadata loaded = scratch.GetMetadata();
    if (loaded.width != meta.width || loaded.height != meta.height ||
        loaded.mipLevels != meta.mipLevels || loaded.format != meta.format ||
        loaded.dimension != meta.dimension || loaded.arraySize != meta.arraySize ||
        loaded.depth != meta.depth || loaded.miscFlags != meta.miscFlags)
        return false;

    // Every face of every mip in DirectX cube order, one face chain at a
    // time through level_texture::inspect: exact dimensions plus the same
    // rowPitch/slicePitch checks the hash below is computed over.
    std::uint64_t faceBytes = 0, faceHash = 0;
    for (std::size_t face = 0; face < level_reflection::kFaceCount; ++face) {
        level_texture::Image view{};
        view.width = edge;
        view.height = edge;
        view.format = format;
        view.mips.reserve(meta.mipLevels);
        std::uint32_t w = edge;
        for (std::uint32_t mip = 0; mip < meta.mipLevels; ++mip) {
            // ScratchImage indexes (mip, item, slice): mip i of cube face
            // f is GetImage(i, f, 0) in +X, -X, +Y, -Y, +Z, -Z order.
            const DirectX::Image* img = scratch.GetImage(mip, face, 0);
            if (!img || !img->pixels || img->width != w || img->height != w)
                return false;
            level_texture::Mip m{};
            m.width = static_cast<std::uint32_t>(img->width);
            m.height = static_cast<std::uint32_t>(img->height);
            m.data = img->pixels;
            m.rowPitch = img->rowPitch;
            m.slicePitch = img->slicePitch;
            view.mips.push_back(m);
            w = w > 1u ? w >> 1 : 1u;
        }
        if (!level_texture::inspect(view, faceBytes, faceHash))
            return false;
        if (faceBytes != perFace)
            return false;
    }

    // Tight mip-major rows (all six faces at each mip, in increasing mip
    // order), no conversion: row-by-row copy excludes any decoder pitch
    // padding. The source FNV runs over the decoder rows in the same
    // mip-major order, so it must match the stored-bytes hash
    // exactly; a copy slip fails closed here.
    out.bytes.resize(static_cast<std::size_t>(total));
    level_texture::detail::Fnv1a64 source{};
    {
        std::uint8_t* dst = out.bytes.data();
        std::uint32_t w = edge;
        for (std::uint32_t mip = 0; mip < meta.mipLevels; ++mip) {
            std::uint32_t rowBytes = 0, rows = 0;
            if (!level_texture::layout(format, w, w, rowBytes, rows))
                return false;
            for (std::size_t face = 0; face < level_reflection::kFaceCount; ++face) {
                const DirectX::Image* img = scratch.GetImage(mip, face, 0);
                if (!img || !img->pixels)
                    return false;
                for (std::uint32_t r = 0; r < rows; ++r) {
                    std::memcpy(dst + static_cast<std::size_t>(r) * rowBytes,
                        img->pixels + static_cast<std::size_t>(r) * img->rowPitch, rowBytes);
                    source.updateBytes(
                        img->pixels + static_cast<std::size_t>(r) * img->rowPitch, rowBytes);
                }
                dst += static_cast<std::size_t>(rowBytes) * rows;
            }
            w = w > 1u ? w >> 1 : 1u;
        }
    }

    out.name = key;
    out.edge = edge;
    out.levels = static_cast<std::uint32_t>(meta.mipLevels);
    out.format = format;
    out.hash = level_model_surface::hashBytes(out.bytes.data(), out.bytes.size());
    if (out.hash == 0 || out.hash != source.state)
        return false;
    return level_reflection::validate(out, true);
}

// Resolve a logical reflection cube to a shared immutable cube. Anything
// missing, malformed, over a limit or over the cache bounds returns nullptr
// with no state change and no substitute.
inline std::shared_ptr<const level_reflection::Cube> resolve(const char* name) {
    if (!name || !*name)
        return nullptr;
    const std::string key = normalizeName(name);
    if (!level_model_surface::validName(key))
        return nullptr;

    State& s = state();
    const auto cached = s.cache.find(key);
    if (cached != s.cache.end())
        return cached->second;

    string_path path{};
    if (!FS.exist(path, "$level$", key.c_str(), ".dds") &&
        !FS.exist(path, "$game_saves$", key.c_str(), ".dds") &&
        !FS.exist(path, "$game_textures$", key.c_str(), ".dds"))
        return nullptr;
    IReader* file = FS.r_open(path);
    if (!file)
        return nullptr;

    // RAII: the FS reader closes on every path below, including an
    // exception from the decode allocation or the cache insert.
    struct ReaderGuard {
        IReader* reader = nullptr;
        ~ReaderGuard() {
            if (reader)
                FS.r_close(reader);
        }
    };
    const ReaderGuard guard{file};

    level_reflection::Cube cube{};
    if (!decodeDds(reinterpret_cast<const std::uint8_t*>(file->pointer()),
            static_cast<std::size_t>(file->length()), key, cube))
        return nullptr;

    if (s.cache.size() >= level_reflection::maxCubes ||
        s.bytes + cube.bytes.size() > level_reflection::maxCacheBytes)
        return nullptr;
    auto shared = std::make_shared<const level_reflection::Cube>(std::move(cube));
    s.cache.emplace(key, shared);
    // Counted only after the insert commits, so a throwing emplace leaves
    // the budget untouched.
    s.bytes += shared->bytes.size();
    return shared;
}

// Called at level unload and on poisoned runs: cubes never cross a level.
inline void clear() { state() = State{}; }

} // namespace level_reflection_images
