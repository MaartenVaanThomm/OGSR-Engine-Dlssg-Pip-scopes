#pragma once
// N4 M1 level texture loader, R4 side. Included from R4 translation units after
// stdafx.h / r4.h. Reads the level shader table texture lists already collected
// in level_catalog::instance(), resolves every referenced DDS through the
// engine FS ($level$, $game_saves$, $game_textures$) and decodes it with the
// same DirectXTex call as CRender::texture_load, fills the shared
// level_texture::instance() catalog and logs LEVELTEX lines. In native runs the
// decoded images are uploaded through r5::texture* with readback verification.
// Texture failures never FATAL: the first failure emits one named LEVELTEX
// error and stops the load.
// Author: GLM-5.3-flash (T3 Code)

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <vector>

#include <DirectXTex.h>
#include <shellapi.h>

#include "../../Include/level_catalog.h"
#include "../../Include/level_texture.h"
#include "../xrRenderDX10/r5_texture_upload.h"

extern ENGINE_API bool g_r5_native;
extern ENGINE_API int g_current_renderer;

namespace level_texture_loader {

struct State {
    bool parsed = false;
    bool enabled = false; // exact -level_materials mode pairing seen
    bool native = false;  // -r5_native -level_live variant
};

inline State& state() {
    static State s;
    return s;
}

inline void initOnce() {
    State& s = state();
    if (s.parsed)
        return;
    s.parsed = true;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return;
    bool materials = false, live = false, control = false, catalog = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-level_materials") == 0)
            materials = true;
        else if (std::wcscmp(argv[i], L"-level_live") == 0)
            live = true;
        else if (std::wcscmp(argv[i], L"-level_live_control") == 0)
            control = true;
        else if (std::wcscmp(argv[i], L"-level_catalog") == 0)
            catalog = true;
    }
    LocalFree(argv);

    if (!materials)
        return;
    if (g_r5_native && live && !control) {
        s.native = true;
        s.enabled = true;
    } else if (!g_r5_native && g_current_renderer != 5 && control && catalog && !live) {
        s.enabled = true;
    }
}

// ASCII case fold; backslashes stay. The FS search appends ".dds", so a
// trailing ".dds" must not survive into the stored name.
inline std::string normalizeTextureName(const char* begin, const char* end) {
    std::string name;
    name.reserve(static_cast<size_t>(end - begin));
    for (const char* p = begin; p != end; ++p) {
        const char c = *p;
        name.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".dds") == 0)
        name.resize(name.size() - 4);
    return name;
}

// Decoded DXGI format onto the portable enum; anything outside the contract is
// Invalid and reported, never inferred.
inline level_texture::Format mapFormat(DXGI_FORMAT format) {
    using level_texture::Format;
    switch (format) {
    case DXGI_FORMAT_BC1_UNORM: return Format::BC1;
    case DXGI_FORMAT_BC1_UNORM_SRGB: return Format::BC1_SRGB;
    case DXGI_FORMAT_BC2_UNORM: return Format::BC2;
    case DXGI_FORMAT_BC2_UNORM_SRGB: return Format::BC2_SRGB;
    case DXGI_FORMAT_BC3_UNORM: return Format::BC3;
    case DXGI_FORMAT_BC3_UNORM_SRGB: return Format::BC3_SRGB;
    case DXGI_FORMAT_BC4_UNORM: return Format::BC4;
    case DXGI_FORMAT_BC4_SNORM: return Format::BC4_SNORM;
    case DXGI_FORMAT_BC5_UNORM: return Format::BC5;
    case DXGI_FORMAT_BC5_SNORM: return Format::BC5_SNORM;
    case DXGI_FORMAT_BC6H_UF16: return Format::BC6H_UF16;
    case DXGI_FORMAT_BC6H_SF16: return Format::BC6H_SF16;
    case DXGI_FORMAT_BC7_UNORM: return Format::BC7;
    case DXGI_FORMAT_BC7_UNORM_SRGB: return Format::BC7_SRGB;
    case DXGI_FORMAT_R8G8B8A8_UNORM: return Format::RGBA8;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return Format::RGBA8_SRGB;
    case DXGI_FORMAT_B8G8R8A8_UNORM: return Format::BGRA8;
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return Format::BGRA8_SRGB;
    case DXGI_FORMAT_B8G8R8X8_UNORM: return Format::BGRX8;
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB: return Format::BGRX8_SRGB;
    case DXGI_FORMAT_R8_UNORM: return Format::R8;
    case DXGI_FORMAT_R8G8_UNORM: return Format::RG8;
    case DXGI_FORMAT_A8_UNORM: return Format::A8;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return Format::RGBA16F;
    default: return Format::Invalid;
    }
}

// Called from CRender::level_Load just after the LEVELCAT ready block; the
// level catalog shader table is complete by then.
inline void load() {
    initOnce();
    State& s = state();
    if (!s.enabled)
        return;

    auto& cat = level_texture::instance();
    bool failed = false;
    auto fail = [&failed](const char* reason, const std::string& detail) {
        if (failed)
            return;
        failed = true;
        if (detail.empty())
            Msg("LEVELTEX error %s", reason);
        else
            Msg("LEVELTEX error %s %s", reason, detail.c_str());
    };

    // One material per shader id; dense zero-based texture ids in deterministic
    // first-appearance order across the whole table. Empty shader 0 stays a
    // material with no family and no textures.
    const std::vector<std::string>& shaders = level_catalog::instance().shaders;
    if (shaders.empty()) {
        fail("bad_shader_table", "");
        return;
    }
    cat.materials.clear();
    cat.names.clear();
    cat.ready = false;
    std::unordered_map<std::string, uint32_t> nameToId;
    for (uint32_t shaderId = 0; shaderId < shaders.size(); ++shaderId) {
        level_texture::Material material{};
        const std::string& full = shaders[shaderId];
        if (!full.empty()) {
            if (shaderId == 0) {
                fail("bad_shader_name", "shader=0");
                return;
            }
            const size_t slash = full.find('/');
            if (slash == std::string::npos || slash == 0) {
                fail("bad_shader_name", "shader=" + std::to_string(shaderId));
                return;
            }
            material.family = full.substr(0, slash);
            size_t pos = slash + 1;
            for (;;) {
                const size_t comma = full.find(',', pos);
                const size_t end = comma == std::string::npos ? full.size() : comma;
                if (end == pos) {
                    fail("bad_texture_name", "shader=" + std::to_string(shaderId));
                    return;
                }
                const std::string texture = normalizeTextureName(full.data() + pos, full.data() + end);
                if (texture.empty()) {
                    fail("bad_texture_name", "shader=" + std::to_string(shaderId));
                    return;
                }
                uint32_t textureId = 0;
                const auto found = nameToId.find(texture);
                if (found == nameToId.end()) {
                    textureId = static_cast<uint32_t>(cat.names.size());
                    cat.names.push_back(texture);
                    nameToId.emplace(texture, textureId);
                } else {
                    textureId = found->second;
                }
                material.textures.push_back(textureId);
                if (comma == std::string::npos)
                    break;
                pos = comma + 1;
            }
        }
        cat.materials.push_back(std::move(material));
    }

    // smp_base: fixed wrap xyz aniso min/mag/mip, driven by the console filter
    // parameters like dx10SamplerStateCache.
    level_texture::Sampler sampler{};
    const int anisotropy = ps_r__tf_Anisotropic;
    sampler.anisotropy = anisotropy < 1 ? 1u : (anisotropy > 16 ? 16u : static_cast<uint32_t>(anisotropy));
    sampler.mipBias = ps_r__tf_Mipbias;
    cat.sampler = sampler;

    Msg("LEVELTEX begin native=%u shaders=%u textures=%u aniso=%u bias=%g",
        s.native ? 1u : 0u,
        static_cast<uint32_t>(shaders.size()),
        static_cast<uint32_t>(cat.names.size()),
        sampler.anisotropy,
        sampler.mipBias);

    if (s.native && !cat.names.empty() &&
        !r5::textureBegin(static_cast<uint32_t>(cat.names.size()), sampler)) {
        fail("begin_failed", "");
        return;
    }

    uint64_t totalBytes = 0;
    uint64_t totalMips = 0;
    for (uint32_t id = 0; id < cat.names.size() && !failed; ++id) {
        const std::string& name = cat.names[id];
        string_path path{};
        if (!FS.exist(path, "$level$", name.c_str(), ".dds") &&
            !FS.exist(path, "$game_saves$", name.c_str(), ".dds") &&
            !FS.exist(path, "$game_textures$", name.c_str(), ".dds")) {
            fail("missing_file", "name=" + name);
            break;
        }
        IReader* file = FS.r_open(path);
        if (!file) {
            fail("open_failed", "name=" + name);
            break;
        }

        // Same exact library call and flags as CRender::texture_load; decoded
        // metadata is kept as-is (no compressed rounding, no sRGB inference).
        DirectX::TexMetadata meta{};
        DirectX::ScratchImage scratch{};
        const HRESULT hr = DirectX::LoadFromDDSMemory(reinterpret_cast<const uint8_t*>(file->pointer()),
            file->length(), DirectX::DDS_FLAGS_PERMISSIVE, &meta, scratch);
        if (FAILED(hr)) {
            FS.r_close(file);
            fail("decode_failed", "name=" + name + " hr=" + std::to_string(static_cast<long long>(hr)));
            break;
        }

        // Nonzero 2D only, exactly one slice, bounded dimensions.
        level_texture::Image image{};
        image.id = id;
        if (meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || meta.arraySize != 1 || meta.depth != 1 ||
            meta.width == 0 || meta.height == 0 || meta.width > level_texture::maxDimension ||
            meta.height > level_texture::maxDimension || meta.mipLevels == 0 ||
            scratch.GetImageCount() != meta.mipLevels) {
            FS.r_close(file);
            fail("bad_shape", "name=" + name);
            break;
        }
        image.width = static_cast<uint32_t>(meta.width);
        image.height = static_cast<uint32_t>(meta.height);
        image.format = mapFormat(meta.format);
        if (image.format == level_texture::Format::Invalid) {
            FS.r_close(file);
            fail("bad_format",
                "name=" + name + " format=" + std::to_string(static_cast<uint32_t>(meta.format)));
            break;
        }
        image.mips.reserve(meta.mipLevels);
        for (size_t i = 0; i < scratch.GetImageCount(); ++i) {
            const DirectX::Image& src = scratch.GetImages()[i];
            level_texture::Mip mip{};
            mip.width = static_cast<uint32_t>(src.width);
            mip.height = static_cast<uint32_t>(src.height);
            mip.data = src.pixels;
            mip.rowPitch = src.rowPitch;
            mip.slicePitch = src.slicePitch;
            image.mips.push_back(mip);
        }

        uint64_t bytes = 0;
        uint64_t sourceHash = 0;
        if (!level_texture::inspect(image, bytes, sourceHash)) {
            FS.r_close(file);
            fail("inspect_failed", "name=" + name);
            break;
        }

        char sourceHex[17];
        char verifiedHex[17] = "-";
        level_catalog::Fnv1a64::formatHex(sourceHash, sourceHex, sizeof(sourceHex));
        if (s.native) {
            // Scratch stays alive across the upload; its pointers are gone
            // when the scope ends.
            uint64_t verifiedHash = 0;
            if (!r5::textureUpload(image, verifiedHash)) {
                FS.r_close(file);
                fail("upload_failed", "name=" + name);
                break;
            }
            level_catalog::Fnv1a64::formatHex(verifiedHash, verifiedHex, sizeof(verifiedHex));
        }

        Msg("LEVELTEX image %u %s %s %u %u %u %llu %s %s", id, name.c_str(),
            level_texture::formatName(image.format), image.width, image.height,
            static_cast<uint32_t>(image.mips.size()), static_cast<unsigned long long>(bytes), sourceHex,
            verifiedHex);
        totalBytes += bytes;
        totalMips += image.mips.size();

        FS.r_close(file);
    }
    if (failed)
        return;
    if (s.native && !r5::textureEnd()) {
        fail("end_failed", "");
        return;
    }

    cat.ready = true;
    Msg("LEVELTEX ready %u %llu %llu", static_cast<uint32_t>(cat.names.size()),
        static_cast<unsigned long long>(totalMips), static_cast<unsigned long long>(totalBytes));
}

// Called from CRender::level_Unload after the LEVELCAT unload block (and after
// r5::levelUnload freed the native textures).
inline void unload() {
    auto& cat = level_texture::instance();
    if (cat.ready)
        Msg("LEVELTEX unload %u", static_cast<uint32_t>(cat.names.size()));
    cat = level_texture::Catalog{};
}

} // namespace level_texture_loader
