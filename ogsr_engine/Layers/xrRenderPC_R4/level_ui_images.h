#pragma once
// N6 M4 worker G: CPU DDS resolver and movie snapshot for the -level_ui
// portable interface (Include/level_ui.h, worker B). Included from engine
// translation units after the PCH (dx10SH_Texture.cpp); never before it.
//
// level_ui_images::resolve(name, role, width, height) resolves the actual VFS
// DDS by name through the same engine FS roots as the level texture loader
// and decodes it with the same DirectXTex call as CRender::texture_load.
// Only the base mip is retained as tightly packed R8G8B8A8_UNORM bytes
// (DirectXTex MakeLinear, no gamma; copy pitch; alpha and colour preserved
// for every role - unlike the Vulkan UI decoder this keeps the raw stored
// channels and never rewrites font/inverse-alpha data). The requested
// width/height must match the decoded base mip exactly; missing,
// unsupported or mismatched input returns nullptr. The FNV-1a 64 hash is
// computed over the raw rgba bytes only (level_ui::hashBytes).
//
// Role::Movie never touches the VFS: it returns the latest sampled video
// snapshot stored by noteMovieFrame from CTexture::apply_theora (raw V U Y A
// bytes of the nominal padded frame, one snapshot per name, replaced not
// accumulated). If the decoder did not update this frame the previous
// snapshot is reused.
//
// State is a shared static inline cache, bounded (max 256 entries and
// 256 MiB of base data across static and movie images). level_ui_images::
// clear() drops everything; worker H calls it at DestroyDevice and level
// unload. No GPU, device, mapping or readback anywhere: this is CPU only.
// Author: Mistral Large 4 (Mistral Vibe, T3 Code)

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXTex.h>

#include "../../Include/level_ui.h"

namespace level_ui_images {

constexpr uint32_t maxDimension = 16384;
constexpr size_t maxEntries = 256;
constexpr uint64_t maxBytes = uint64_t(256) * 1024 * 1024;

struct State {
    std::unordered_map<std::string, std::shared_ptr<const level_ui::Image>> cache;
    std::unordered_map<std::string, std::shared_ptr<const level_ui::Image>> movies;
    uint64_t bytes = 0;
};

inline State& state() {
    static State s;
    return s;
}

// ASCII lowercase, original separators kept, trailing ".dds" stripped:
// matches the logical normalized texture name D passes in.
inline std::string normalizeName(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (const char c : name)
        out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    if (out.size() >= 4 && out.compare(out.size() - 4, 4, ".dds") == 0)
        out.resize(out.size() - 4);
    return out;
}

// Base-mip DDS decode to tightly packed R8G8B8A8_UNORM, raw channels kept.
// Same DirectXTex entry point and permissive flags as CRender::texture_load.
inline bool decodeDdsBaseMip(const uint8_t* data, size_t size, level_ui::Image& out) {
    DirectX::TexMetadata meta{};
    DirectX::ScratchImage scratch{};
    const HRESULT hr = DirectX::LoadFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, &meta, scratch);
    if (FAILED(hr))
        return false;
    if (meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || meta.arraySize != 1 || meta.depth != 1 ||
        meta.mipLevels == 0 || meta.width == 0 || meta.height == 0 || meta.width > maxDimension ||
        meta.height > maxDimension)
        return false;

    const DirectX::Image* base = scratch.GetImage(0, 0, 0);
    if (!base || !base->pixels)
        return false;

    // Stored display-space values, no gamma: MakeLinear only.
    DirectX::Image linear = *base;
    linear.format = DirectX::MakeLinear(linear.format);
    DirectX::ScratchImage converted;
    constexpr DXGI_FORMAT rgba8 = DXGI_FORMAT_R8G8B8A8_UNORM;
    const HRESULT cv = DirectX::IsCompressed(linear.format)
        ? DirectX::Decompress(linear, rgba8, converted)
        : (linear.format != rgba8
            ? DirectX::Convert(linear, rgba8, DirectX::TEX_FILTER_FORCE_NON_WIC, DirectX::TEX_THRESHOLD_DEFAULT, converted)
            : S_OK);
    if (FAILED(cv))
        return false;

    const DirectX::Image* rgba = converted.GetImageCount() ? converted.GetImage(0, 0, 0) : &linear;
    if (!rgba || !rgba->pixels)
        return false;

    const size_t rowBytes = rgba->width * 4;
    out.width = static_cast<uint32_t>(rgba->width);
    out.height = static_cast<uint32_t>(rgba->height);
    out.rgba.resize(rowBytes * rgba->height);
    for (size_t y = 0; y < rgba->height; ++y)
        std::memcpy(out.rgba.data() + y * rowBytes, rgba->pixels + y * rgba->rowPitch, rowBytes);
    out.hash = level_ui::hashBytes(out.rgba.data(), out.rgba.size());
    return out.hash != 0;
}

// Resolve a logical texture name to an immutable base-mip image. Movie names
// come from the video snapshot map instead of the VFS. Dimensions must match.
inline std::shared_ptr<const level_ui::Image> resolve(const std::string& name, level_ui::Role role,
    uint32_t width, uint32_t height) {
    const std::string key = normalizeName(name);
    if (key.empty() || width == 0 || height == 0 || width > maxDimension || height > maxDimension)
        return nullptr;

    State& s = state();
    if (role == level_ui::Role::Movie) {
        const auto found = s.movies.find(key);
        if (found == s.movies.end())
            return nullptr;
        if (found->second->width != width || found->second->height != height)
            return nullptr;
        return found->second;
    }

    const auto cached = s.cache.find(key);
    if (cached != s.cache.end()) {
        if (cached->second->width != width || cached->second->height != height)
            return nullptr;
        return cached->second;
    }

    string_path path{};
    if (!FS.exist(path, "$level$", key.c_str(), ".dds") &&
        !FS.exist(path, "$game_saves$", key.c_str(), ".dds") &&
        !FS.exist(path, "$game_textures$", key.c_str(), ".dds"))
        return nullptr;
    IReader* file = FS.r_open(path);
    if (!file)
        return nullptr;

    level_ui::Image image{};
    const bool ok = decodeDdsBaseMip(reinterpret_cast<const uint8_t*>(file->pointer()), file->length(), image);
    FS.r_close(file);
    if (!ok || image.width != width || image.height != height)
        return nullptr;

    if (s.cache.size() >= maxEntries || s.bytes + image.rgba.size() > maxBytes)
        return nullptr;
    auto shared = std::make_shared<const level_ui::Image>(std::move(image));
    s.cache.emplace(key, shared);
    s.bytes += shared->rgba.size();
    return shared;
}

// Internal, called only from CTexture::apply_theora (dx10SH_Texture.cpp) when
// level_ui_tap::collecting(): store the latest raw V U Y A frame for a movie
// name, replacing any previous snapshot so movie memory never accumulates.
inline void noteMovieFrame(const std::string& name, uint32_t width, uint32_t height,
    const std::vector<uint8_t>& vuya) {
    if (width == 0 || height == 0 || width > maxDimension || height > maxDimension)
        return;
    const size_t expected = static_cast<size_t>(width) * height * 4;
    if (vuya.size() != expected)
        return;
    State& s = state();
    if (s.movies.size() >= maxEntries && s.movies.find(normalizeName(name)) == s.movies.end())
        return;
    if (s.bytes + vuya.size() > maxBytes)
        return;
    level_ui::Image image{};
    image.width = width;
    image.height = height;
    image.hash = level_ui::hashBytes(vuya.data(), vuya.size());
    image.rgba = vuya;
    auto shared = std::make_shared<const level_ui::Image>(std::move(image));
    const auto key = normalizeName(name);
    const auto old = s.movies.find(key);
    if (old != s.movies.end())
        s.bytes -= old->second->rgba.size();
    s.movies[key] = shared;
    s.bytes += shared->rgba.size();
}

// CPU staging for one decoded movie frame, shared by dx10SH_Texture.cpp.
// Dimensions are verified BEFORE decoding. The pinned decoder's optional
// alpha pass writes data[++pos] and ignores row padding, so the staging
// buffer always carries one extra zeroed sentinel u32 beyond the nominal
// padded frame (frameHeight * paddedWidth); a nonzero sentinel after the
// decode fails the staging (CPU-only coverage check, decoder untouched).
// Only the nominal padded pixels leave this function, as raw bytes in the
// stored V U Y A order; nothing is ever read back from a mapped upload.
// decompress(dst, padding, pos&) must be CTheoraSurface::DecompressFrame.
template <typename F>
inline bool stageMovieFrame(uint32_t paddedWidth, uint32_t frameWidth, uint32_t frameHeight, F&& decompress,
    std::vector<uint8_t>& outVUYA) {
    if (frameWidth == 0 || frameHeight == 0 || paddedWidth < frameWidth || paddedWidth > maxDimension ||
        frameHeight > maxDimension)
        return false;
    const size_t nominal = static_cast<size_t>(paddedWidth) * frameHeight;
    std::vector<uint32_t> staging(nominal + 1, 0u);
    int pos = 0;
    decompress(staging.data(), paddedWidth - frameWidth, pos);
    if (static_cast<uint32_t>(pos) != frameHeight * paddedWidth)
        return false;
    if (staging.back() != 0u)
        return false;
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(staging.data());
    outVUYA.assign(raw, raw + nominal * 4);
    return true;
}

// Called by worker H at DestroyDevice and level unload.
inline void clear() { state() = State{}; }

} // namespace level_ui_images
