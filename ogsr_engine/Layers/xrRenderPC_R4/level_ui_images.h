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
// bytes of the full allocated atlas Width(false) x Height(false), decoded
// rows forward plus zero-filled trailing rows to Height(false), one snapshot
// per name, replaced not accumulated). noteMovieFrame returns bool: false
// means the frame was dropped loudly by the caller, never a stale snapshot.
// If the decoder did not update this frame the previous snapshot is reused.
//
// State is a shared static inline cache, bounded by level_ui::kMaxCachedTextures
// entries and kMaxCachedTextureBytes of base data combined across static DDS and
// movie images, no single image above 128 MiB. A full cache drops images no draw
// holds, movie snapshots first (M4 A7); a destroyed movie texture releases its
// snapshot. level_ui_images::
// clear() drops everything; worker H calls it at DestroyDevice and level
// unload. No GPU, device, mapping or readback anywhere: this is CPU only.
// Author: Mistral Large 4 (Mistral Vibe, T3 Code)

#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXTex.h>

#include "../../Include/level_ui.h"
#include "../../Include/level_ui_cache.h"

namespace level_ui_images {

constexpr uint32_t maxDimension = 16384;
constexpr size_t maxEntries = level_ui::kMaxCachedTextures;
constexpr uint64_t maxBytes = level_ui::kMaxCachedTextureBytes;
constexpr uint64_t maxImageBytes = uint64_t(128) * 1024 * 1024;

struct State {
    level_ui_cache::Store<level_ui::Image> store{maxEntries, maxBytes};
    std::mutex releaseLock;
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
    // Reject invalid size metadata BEFORE any load/decompress allocation.
    DirectX::TexMetadata meta{};
    HRESULT hr = DirectX::GetMetadataFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, meta);
    if (FAILED(hr))
        return false;
    if (meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || meta.arraySize != 1 || meta.depth != 1 ||
        meta.mipLevels == 0 || meta.width == 0 || meta.height == 0 || meta.width > maxDimension ||
        meta.height > maxDimension)
        return false;
    if (static_cast<uint64_t>(meta.width) * meta.height * 4 > maxImageBytes)
        return false;
    // Input footprint guard BEFORE LoadFromDDSMemory: an invalid mip count or
    // multibyte source format can make DirectXTex allocate far beyond the
    // width*height*4 output cap above. Sum the per-mip slice pitches via
    // ComputePitch, bounded to the realistic mip count of the dimensions
    // (mipLevels beyond floor(log2(max(width,height)))+1 are invalid), with
    // overflow guards, and reject cumulative source above 128 MiB.
    const size_t maxDim = meta.width > meta.height ? meta.width : meta.height;
    size_t maxMips = 1;
    while ((size_t(1) << maxMips) <= maxDim)
        ++maxMips;
    if (meta.mipLevels > maxMips)
        return false;
    uint64_t sourceBytes = 0;
    for (size_t mip = 0; mip < meta.mipLevels; ++mip)
    {
        size_t mipWidth = meta.width >> mip;
        size_t mipHeight = meta.height >> mip;
        if (mipWidth == 0)
            mipWidth = 1;
        if (mipHeight == 0)
            mipHeight = 1;
        size_t rowPitch = 0, slicePitch = 0;
        if (FAILED(DirectX::ComputePitch(meta.format, mipWidth, mipHeight, rowPitch, slicePitch)))
            return false;
        if (slicePitch > maxImageBytes - sourceBytes)
            return false;
        sourceBytes += slicePitch;
    }

    DirectX::ScratchImage scratch{};
    hr = DirectX::LoadFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, &meta, scratch);
    if (FAILED(hr))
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
    if (out.rgba.size() > maxImageBytes)
        return false;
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
        auto found = s.store.movie(key);
        if (!found || found->width != width || found->height != height)
            return nullptr;
        return found;
    }

    if (auto cached = s.store.image(key)) {
        if (cached->width != width || cached->height != height)
            return nullptr;
        return cached;
    }

    string_path path{};
    if (!FS.exist(path, "$level$", key.c_str(), ".dds") &&
        !FS.exist(path, "$game_saves$", key.c_str(), ".dds") &&
        !FS.exist(path, "$game_textures$", key.c_str(), ".dds")) {
        // A missing file draws the engine's placeholder, as the texture
        // loader does (dx10Texture.cpp); the caller's size is the placeholder's.
        // A file that exists and is corrupt or mis-sized is still refused.
        if (!FS.exist(path, "$game_textures$", "ed\\ed_not_existing_texture", ".dds"))
            return nullptr;
        Msg("! LEVELUI missing image, placeholder used name=%.255s", key.c_str());
    }
    IReader* file = FS.r_open(path);
    if (!file)
        return nullptr;

    level_ui::Image image{};
    const bool ok = decodeDdsBaseMip(reinterpret_cast<const uint8_t*>(file->pointer()), file->length(), image);
    FS.r_close(file);
    if (!ok || image.width != width || image.height != height)
        return nullptr;

    auto shared = std::make_shared<const level_ui::Image>(std::move(image));
    if (!s.store.addImage(key, shared, shared->rgba.size()))
        return nullptr;
    return shared;
}

// Internal, called only from CTexture::apply_theora (dx10SH_Texture.cpp) when
// level_ui_tap::collecting(): store the latest raw V U Y A atlas (padded
// width x padded height) for a movie name, replacing any previous snapshot
// so movie memory never accumulates. Returns false on any limit violation;
// the caller fails loudly after unmap instead of reusing a stale snapshot.
inline bool noteMovieFrame(const std::string& name, uint32_t width, uint32_t height,
    const std::vector<uint8_t>& vuya, bool keepFirst = false) {
    if (width == 0 || height == 0 || width > maxDimension || height > maxDimension)
        return false;
    const size_t expected = static_cast<size_t>(width) * height * 4;
    if (vuya.size() != expected || vuya.size() > maxImageBytes)
        return false;
    State& s = state();
    const auto key = normalizeName(name);
    if (keepFirst && s.store.movie(key))
        return true;
    level_ui::Image image{};
    image.width = width;
    image.height = height;
    image.hash = level_ui::hashBytes(vuya.data(), vuya.size());
    image.rgba = vuya;
    auto shared = std::make_shared<const level_ui::Image>(std::move(image));
    return s.store.setMovie(key, shared, shared->rgba.size());
}

// True when the budget dropped this movie's snapshot and its texture is still
// there: the frame must be staged again even if the decoder has no new one.
inline bool movieDropped(const std::string& name) { return state().store.wasDropped(normalizeName(name)); }

// Called when a movie texture is destroyed. Textures can unload in parallel.
inline void releaseMovie(const std::string& name) {
    State& s = state();
    const std::lock_guard<std::mutex> lock(s.releaseLock);
    s.store.releaseMovie(normalizeName(name));
}

// CPU staging for one decoded movie frame, shared by dx10SH_Texture.cpp.
// The actual texture atlas is paddedWidth x paddedHeight (pow2 ceil,
// Width(false)/Height(false)); the pinned decoder writes only frameHeight
// padded rows (frameWidth pixels + row padding each). Dimensions are
// verified BEFORE decoding: 0 < real <= padded on BOTH axes and a total
// atlas of at most 128 MiB. The decoder's optional alpha pass writes
// data[++pos] past the decoded rows, so the staging buffer always carries
// one extra zeroed sentinel u32 beyond them (frameHeight * paddedWidth + 1);
// a nonzero sentinel after the decode fails the staging (CPU-only coverage
// check, decoder untouched, alpha never relied on for Movie). The output is
// the full padded atlas as raw bytes in the stored V U Y A order: decoded
// rows forward, zero-filled trailing rows up to paddedHeight. Nothing is
// ever read back from a mapped upload.
// decompress(dst, padding, pos&) must be CTheoraSurface::DecompressFrame.
template <typename F>
inline bool stageMovieFrame(uint32_t paddedWidth, uint32_t paddedHeight, uint32_t frameWidth,
    uint32_t frameHeight, F&& decompress, std::vector<uint8_t>& outVUYA) {
    if (frameWidth == 0 || frameHeight == 0 || paddedWidth < frameWidth || paddedHeight < frameHeight ||
        paddedWidth > maxDimension || paddedHeight > maxDimension)
        return false;
    if (static_cast<uint64_t>(paddedWidth) * paddedHeight * 4 > maxImageBytes)
        return false;
    const size_t decodedRows = static_cast<size_t>(frameHeight) * paddedWidth;
    std::vector<uint32_t> staging(decodedRows + 1, 0u);
    int pos = 0;
    decompress(staging.data(), paddedWidth - frameWidth, pos);
    if (static_cast<uint32_t>(pos) != decodedRows)
        return false;
    if (staging.back() != 0u)
        return false;
    const size_t rowBytes = static_cast<size_t>(paddedWidth) * 4;
    outVUYA.assign(rowBytes * paddedHeight, 0u);
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(staging.data());
    for (uint32_t y = 0; y < frameHeight; ++y)
        std::memcpy(outVUYA.data() + y * rowBytes, raw + y * rowBytes, rowBytes);
    return true;
}

// M4 B14: a screenshot was written to `path`. Drops the image cached under its
// name, so the next draw reads the new file; the GPU copy retires with it.
inline void invalidateSave(const char* path) {
    if (path == nullptr)
        return;
    string_path root{};
    FS.update_path(root, "$game_saves$", "");
    const std::string name = level_ui_cache::saveImageName<std::string>(path, root);
    if (!name.empty())
        state().store.eraseImage(name);
}

// Called by worker H at DestroyDevice and level unload.
inline void clear() { state().store.clear(); }

} // namespace level_ui_images
