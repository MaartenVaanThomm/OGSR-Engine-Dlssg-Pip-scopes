#pragma once
// N7 M1 worker G: CPU DDS resolver for the deferred animated surface images
// (Include/level_model_assets.h, worker B). Included from R4 engine
// translation units after the PCH (stdafx.h / r4.h); never before it: FS,
// IReader and string_path come from the engine PCH like level_ui_images.h.
// Only level_model_assets.h (portable, std + level_texture.h) and
// DirectXTex.h are included here: never level_texture_loader.h or any bridge,
// so this header stays acyclic from r__dsgraph_render.cpp and
// level_live_bridge.h.
//
// resolve(name) looks up one logical texture name through the same engine
// FS roots in the same order as level_texture_loader.h ($level$,
// $game_saves$, $game_textures$) and decodes the DDS with the same
// DirectXTex call as CRender::texture_load. No GPU, texture, WIC, upload or
// readback work anywhere: this is CPU only, single render thread, per level.
//
// Names are normalized before the VFS (ASCII lowercase, '/' folded to '\',
// one trailing ".dds" stripped) and gated by the shared portable validator
// level_model_surface::validName, so empty, null, malformed and traversal
// names return nullptr before any FS call. Missing files take R4's placeholder (see resolve)
// rather than returning nullptr.
//
// Decode is metadata first: the raw file is capped at 128 MiB + 148 B of DDS
// header before any decode, then GetMetadataFromDDSMemory gates dimensions,
// mip count, format, 2D shape and single slice before LoadFromDDSMemory
// runs, and the tight byte sum of every mip (level_texture::layout, no extra
// levels past 1x1) is computed before any allocation. After the load the
// decoded metadata and every mip's width, height, rowPitch and slicePitch
// are verified against the declared chain, the tight rows are copied with no
// conversion, and the FNV-1a64 hash must match level_texture::inspect over
// the same rows; validateImage(image, true) is the last gate. Only the six
// UNORM non-sRGB formats of the portable contract are accepted
// (BC1/BC2/BC3, R8G8B8A8, B8G8R8A8, B8G8R8X8); every other format, arrays,
// cubes, volumes and sRGB spellings fail closed.
//
// State is a shared static inline cache keyed by normalized name, holding
// immutable images until clear: at most level_model_surface::maxImages
// entries across level_model_surface::maxTextureBytes, no eviction, lookup
// before cap, no state change on failure. clear() drops everything at level
// unload and on poisoned runs.
// Author: Muse Spark (Meta, T3 Code)

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXTex.h>

#include "../../Include/level_model_assets.h"
#include "../../Include/level_texture_choice.h"

namespace level_model_images {

constexpr std::uint32_t maxLevels = 15;
// Largest raw DDS accepted before any decode: 128 MiB of payload plus the
// 4 B magic, the 124 B DDS header and the 20 B DX10 extension.
constexpr std::size_t maxRawBytes =
    static_cast<std::size_t>(level_model_surface::maxImageBytes) + 148;

struct State {
    std::unordered_map<std::string, std::shared_ptr<const level_model_surface::Image>> cache;
    // Missing names bound to R4's placeholder; they take no cache slot or bytes.
    std::unordered_map<std::string, std::shared_ptr<const level_model_surface::Image>> placeholders;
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

// Decode one raw DDS file into the tight portable image. Metadata is fully
// gated before LoadFromDDSMemory runs, and the tight allocation happens only
// after every decoded mip checks out. No conversion.
// why, when given, receives the check that refused the file (diagnostic only;
// reasons by Claude Sonnet 5.6).
inline bool decodeDds(const std::uint8_t* data, std::size_t size, const std::string& key,
    level_model_surface::Image& out, std::string* why = nullptr, bool expand565 = false) {
    const auto refuse = [why](const std::string& reason) {
        if (why)
            *why = reason;
        return false;
    };
    if (!data || size == 0 || size > maxRawBytes)
        return refuse("file_size bytes=" + std::to_string(size) + " max=" + std::to_string(maxRawBytes));

    DirectX::TexMetadata meta{};
    if (FAILED(DirectX::GetMetadataFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, meta)))
        return refuse("dds_header");

    // Only for a caller that asks: 5:6:5 texels as BGRX8, each channel rounded
    // to the nearest 8-bit value of the UNORM number D3D11 samples.
    if (expand565 && meta.format == DXGI_FORMAT_B5G6R5_UNORM) {
        DirectX::ScratchImage packed{}, wide{};
        DirectX::Blob blob;
        if (FAILED(DirectX::LoadFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, nullptr, packed)) ||
            FAILED(DirectX::Convert(packed.GetImages(), packed.GetImageCount(), packed.GetMetadata(),
                DXGI_FORMAT_B8G8R8X8_UNORM, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, wide)) ||
            FAILED(DirectX::SaveToDDSMemory(wide.GetImages(), wide.GetImageCount(), wide.GetMetadata(),
                DirectX::DDS_FLAGS_NONE, blob)))
            return refuse("expand_565");
        return decodeDds(static_cast<const std::uint8_t*>(blob.GetBufferPointer()), blob.GetBufferSize(), key, out, why);
    }

    level_texture::Format format = level_texture::Format::Invalid;
    const std::string shape = " dxgi=" + std::to_string(static_cast<int>(meta.format)) + " size=" +
        std::to_string(meta.width) + "x" + std::to_string(meta.height) + " mips=" + std::to_string(meta.mipLevels) +
        " array=" + std::to_string(meta.arraySize) + " depth=" + std::to_string(meta.depth) +
        " bytes=" + std::to_string(size);
    if (!mapFormat(meta.format, format))
        return refuse("format" + shape);
    if (meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || meta.arraySize != 1 || meta.depth != 1)
        return refuse("not_single_2d" + shape);
    if (meta.width < 1 || meta.height < 1 || meta.width > level_texture::maxDimension ||
        meta.height > level_texture::maxDimension)
        return refuse("dimension_limit max=" + std::to_string(level_texture::maxDimension) + shape);
    if (meta.mipLevels < 1 || meta.mipLevels > maxLevels)
        return refuse("mip_count" + shape);

    // Tight byte total of the declared chain, before any allocation; mirrors
    // the portable validateImage rule (partial chains allowed, nothing past
    // 1x1). Every mip's level_texture::layout must succeed.
    std::uint64_t tight = 0;
    {
        std::size_t w = meta.width, h = meta.height;
        for (std::size_t i = 0; i < meta.mipLevels; ++i) {
            std::uint32_t rowBytes = 0, rows = 0;
            if (!level_texture::layout(format, static_cast<std::uint32_t>(w),
                    static_cast<std::uint32_t>(h), rowBytes, rows))
                return refuse("chain" + shape);
            const std::uint64_t mipBytes = static_cast<std::uint64_t>(rowBytes) * rows;
            if (mipBytes > level_model_surface::maxImageBytes - tight)
                return refuse("byte_limit" + shape); // would exceed the exact tight max
            tight += mipBytes;
            if (w == 1 && h == 1) {
                if (i + 1 < meta.mipLevels)
                    return refuse("extra_mips" + shape); // extra levels past 1x1
                break;
            }
            w = w > 1 ? w >> 1 : 1;
            h = h > 1 ? h >> 1 : 1;
        }
    }
    if (tight == 0 || tight > level_model_surface::maxImageBytes)
        return refuse("chain" + shape);

    DirectX::ScratchImage scratch{};
    if (FAILED(DirectX::LoadFromDDSMemory(data, size, DirectX::DDS_FLAGS_PERMISSIVE, nullptr, scratch)))
        return refuse("load" + shape);
    if (scratch.GetImageCount() != meta.mipLevels)
        return refuse("load" + shape);

    // Decoded metadata must repeat the declared chain exactly.
    const DirectX::TexMetadata loaded = scratch.GetMetadata();
    if (loaded.width != meta.width || loaded.height != meta.height ||
        loaded.mipLevels != meta.mipLevels || loaded.format != meta.format ||
        loaded.dimension != meta.dimension || loaded.arraySize != meta.arraySize ||
        loaded.depth != meta.depth)
        return refuse("decoded_mismatch" + shape);

    // Per-mip width, height, rowPitch and slicePitch against the chain, via
    // the same inspect view the hash below is computed over.
    level_texture::Image view{};
    view.width = static_cast<std::uint32_t>(meta.width);
    view.height = static_cast<std::uint32_t>(meta.height);
    view.format = format;
    view.mips.reserve(meta.mipLevels);
    {
        std::size_t w = meta.width, h = meta.height;
        for (std::size_t i = 0; i < meta.mipLevels; ++i) {
            // ScratchImage indexes (mip, item, slice): mip i of the single
            // 2D slice is GetImage(i, 0, 0).
            const DirectX::Image* img = scratch.GetImage(i, 0, 0);
            if (!img || !img->pixels || img->width != w || img->height != h)
                return refuse("decoded_mismatch" + shape);
            level_texture::Mip mip{};
            mip.width = static_cast<std::uint32_t>(img->width);
            mip.height = static_cast<std::uint32_t>(img->height);
            mip.data = img->pixels;
            mip.rowPitch = img->rowPitch;
            mip.slicePitch = img->slicePitch;
            view.mips.push_back(mip);
            w = w > 1 ? w >> 1 : 1;
            h = h > 1 ? h >> 1 : 1;
        }
    }

    std::uint64_t bytes = 0, sourceHash = 0;
    if (!level_texture::inspect(view, bytes, sourceHash))
        return refuse("inspect" + shape);
    if (bytes != tight)
        return refuse("inspect" + shape);

    // Tight rows, no conversion: row-by-row copy excludes any decoder pitch
    // padding, so the stored bytes hash exactly like the inspect view.
    out.bytes.resize(static_cast<std::size_t>(tight));
    {
        std::uint8_t* dst = out.bytes.data();
        for (const level_texture::Mip& mip : view.mips) {
            std::uint32_t rowBytes = 0, rows = 0;
            if (!level_texture::layout(format, mip.width, mip.height, rowBytes, rows))
                return refuse("inspect" + shape);
            for (std::uint32_t r = 0; r < rows; ++r)
                std::memcpy(dst + static_cast<std::size_t>(r) * rowBytes,
                    mip.data + static_cast<std::size_t>(r) * mip.rowPitch, rowBytes);
            dst += static_cast<std::size_t>(rowBytes) * rows;
        }
    }

    out.name = key;
    out.width = view.width;
    out.height = view.height;
    out.levels = static_cast<std::uint32_t>(meta.mipLevels);
    out.format = format;
    out.hash = level_model_surface::hashBytes(out.bytes.data(), out.bytes.size());
    if (out.hash == 0 || out.hash != sourceHash)
        return refuse("inspect" + shape);
    return level_model_surface::validateImage(out, true) || refuse("validate" + shape);
}

// Resolve a logical model texture to a shared immutable image. A missing file
// takes R4's placeholder, logged once per name. Anything else that is
// malformed, over a limit or over the cache bounds returns nullptr
// with no state change and no substitute. why, when given, names the refusal.
inline std::shared_ptr<const level_model_surface::Image> resolve(const char* name, std::string* why = nullptr,
    bool expand565 = false, bool still = false) {
    const auto refuse = [why](const std::string& reason) {
        if (why)
            *why = reason;
        return nullptr;
    };
    if (!name || !*name)
        return refuse("empty_name");
    const std::string key = normalizeName(name);
    if (!level_model_surface::validName(key))
        return refuse("bad_name");

    State& s = state();
    const auto cached = s.cache.find(key);
    if (cached != s.cache.end())
        return cached->second;
    const auto substituted = s.placeholders.find(key);
    if (substituted != s.placeholders.end())
        return substituted->second;

    string_path path{};
    // R4 takes a .seq before a same-named .dds (CTexture::Load); every frame is loaded and
    // kept now. A frame that cannot be loaded is left out, as R4 leaves a null surface out;
    // a missing frame file takes R4's placeholder. An unusable .seq (no rate, no frames)
    // keeps the still image: R4 would divide by zero there (Claude Sonnet 5.6).
    if (!still && vk_ui_seq::usesSequence([&](const char* extension) {
            return !!FS.exist(path, "$game_textures$", key.c_str(), extension);
        })) {
        vk_ui_seq::Sequence sequence;
        if (IReader* reader = FS.r_open(path)) {
            vk_ui_seq::parse({static_cast<const char*>(reader->pointer()), static_cast<std::size_t>(reader->length())},
                sequence);
            FS.r_close(reader);
        }
        auto animation = std::make_shared<level_model_surface::Animation>();
        animation->sequence = sequence;
        animation->sequence.frames.clear();
        std::uint64_t bytes = 0;
        std::unordered_map<std::string, std::shared_ptr<const level_model_surface::Image>> loaded; // a file may repeat
        for (const std::string& frame : sequence.frames) {
            const std::string frameKey = vk_ui_seq::textureName(frame);
            auto& kept = loaded[frameKey];
            if (!kept) {
                const auto image = resolve(frameKey.c_str(), why, expand565, true);
                if (!image)
                    continue;
                level_model_surface::Image copy = *image;
                copy.animation.reset();
                copy.name = frameKey + std::string(level_model_surface::kSequenceMark) + key;
                bytes += copy.bytes.size();
                kept = std::make_shared<const level_model_surface::Image>(std::move(copy));
            }
            animation->sequence.frames.push_back(frame);
            animation->images.push_back(kept);
        }
        if (!animation->images.empty()) {
            if (s.bytes + bytes > level_model_surface::maxTextureBytes)
                return refuse("cache_byte_limit sequence bytes=" + std::to_string(bytes));
            level_model_surface::Image base = *animation->images.front();
            base.name = key;
            bytes += base.bytes.size();
            Msg("LEVELMODELIMAGE sequence name=[%s] frames=%u ms=%u cycled=%u", key.c_str(),
                static_cast<unsigned>(animation->images.size()), animation->sequence.msPerFrame,
                animation->sequence.cycled ? 1u : 0u);
            base.animation = std::move(animation);
            auto shared = std::make_shared<const level_model_surface::Image>(std::move(base));
            s.cache.insert_or_assign(key, shared);
            s.bytes += bytes;
            return shared;
        }
    }

    // Missing files follow R4 (level_texture_choice.h; Claude Sonnet 5.6).
    const auto choice = level_texture_choice::choose(key, [&](level_texture_choice::Root root, const char* extension) {
        const char* folder = root == level_texture_choice::Root::Level ? "$level$"
            : root == level_texture_choice::Root::Saves ? "$game_saves$" : "$game_textures$";
        return !!FS.exist(path, folder, key.c_str(), extension);
    });
    if (choice.source == level_texture_choice::Source::NotDds)
        return refuse("not_a_dds_texture");
    if (choice.source == level_texture_choice::Source::PlaceholderMissing)
        return refuse("placeholder_missing");
    if (choice.source == level_texture_choice::Source::Placeholder) {
        const std::string placeholder = choice.placeholder;
        std::shared_ptr<const level_model_surface::Image> image = resolve(placeholder.c_str(), why);
        if (!image)
            return image;
        s.placeholders.emplace(key, image);
        Msg("LEVELMODELIMAGE missing name=[%s] placeholder=[%s]", key.c_str(), placeholder.c_str());
        return image;
    }
    IReader* file = FS.r_open(path);
    if (!file)
        return refuse(std::string("open_failed path=") + path);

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

    level_model_surface::Image image{};
    if (!decodeDds(reinterpret_cast<const std::uint8_t*>(file->pointer()),
            static_cast<std::size_t>(file->length()), key, image, why, expand565))
        return nullptr;

    if (s.cache.size() >= level_model_surface::maxImages)
        return refuse("cache_image_count held=" + std::to_string(s.cache.size()) + " max=" +
            std::to_string(level_model_surface::maxImages) + " held_bytes=" + std::to_string(s.bytes));
    if (s.bytes + image.bytes.size() > level_model_surface::maxTextureBytes)
        return refuse("cache_byte_limit held=" + std::to_string(s.bytes) + " image=" +
            std::to_string(image.bytes.size()) + " max=" + std::to_string(level_model_surface::maxTextureBytes) +
            " images=" + std::to_string(s.cache.size()));
    auto shared = std::make_shared<const level_model_surface::Image>(std::move(image));
    s.cache.emplace(key, shared);
    // Counted only after the insert commits, so a throwing emplace leaves
    // the budget untouched.
    s.bytes += shared->bytes.size();
    return shared;
}

// Called at level unload and on poisoned runs: images never cross a level.
inline void clear() { state() = State{}; }

} // namespace level_model_images
