#pragma once
// Vulkan native N4 level texture ingestion (engine-only, CPU decode).
//
// Selectively ported from the DX12 N4 M1/M2/M3 loader
// ogsr_engine/Layers/xrRenderPC_R4/level_texture_loader.h at
// 459263f0cbea22e2b1a22a2c46e5e92acb09a56c. Original credit:
// Author: GLM-5.3-flash (T3 Code)
//
// Vulkan adaptation and this byline:
// Author: Amazon Ergo 1.0 (Bedrock US), model ID us.amazon.ergo-1.0,
// provider amazon-bedrock, 14 December 2026.
// AI-Model: Amazon Ergo 1.0 (Bedrock US; us.amazon.ergo-1.0; amazon-bedrock).
//
// Marker fix byline:
// Author: Mistral Vibe (mistral-large-4-0.0), 14 December 2026.
// N7.1 native tessellation flag source and gate diagnostics by Gemini 4 Hydrogen (Medium), 14 December 2026.
//
// N4.2 reuses this loader for the R4 control sink as well. The sink declares
// static constexpr bool nativePath; R4 sets it false so LEVELTEX begin carries
// native=0, and upload leaves verifiedHash=0, so the image marker keeps '-'
// for the verified field. Only the native path (readback-verified) fills it;
// the R4 path claims no GPU verification.
// failLoad() calls the sink's reset(); the native sink reset is a no-op and
// the R4 sink releases the r4surface factory. No default mode changes.
//
// N7 M1 -level_static_inputs (Mistral Vibe, mistral-large-4-0, 14 December
// 2026): with staticInputs armed, the static material metadata/calibration
// gate (vk_static_material::init) runs on BOTH backends right after
// buildSurfaceBindings and before the sink learns the image count, so the
// resolver's texture names are decoded and uploaded with the stock ones and
// every previous texture id stays put; init is then validated with the real
// console parameter words (vk_static_material::validate). Any failure resets
// both catalogs and returns false exactly like the other load failures; the
// generation is unloaded on every failure path and at unload(). The API stays
// transactional: nothing is committed before sink.begin succeeds. No D3D.
//
// N71Armed2 -level_model_inputs (Gemini 4 Hydrogen (Medium), 15 December 2026):
// when modelInputs is armed (requiring staticInputs), initialise vk_model_material
// against the ready static generation after vk_static_material::validate, and
// release vk_model_material::unload() before vk_static_material::unload() on
// unload() and every partial/failure path.
//
// Boundary: this header consumes level_reader::Level directly (shader.raw by
// shader id), uses the engine filesystem / CInifile / Msg and the same
// DirectXTex DDS decoder call as CRender::texture_load, and fills the portable
// level_texture::instance() and level_surface::instance() catalogs. It has no
// r5, D3D device, renderer resource manager or R4 texture factory dependency.
// A caller-provided Sink owns every backend resource. The decoder's image and
// mip pointers are borrowed and valid only for the duration of sink.upload().
//
// Fail closed: any malformed table, missing configuration or DDS, decode or
// shape/format error, accounting mismatch, Sink failure or static gate failure
// returns false, leaves both catalogs not-ready and never falls back to a
// reduced mode.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <DirectXTex.h>

#include "../../Include/level_catalog.h"
#include "../../Include/level_reader.h"
#include "../../Include/level_surface.h"
#include "../../Include/level_texture.h"
#include "vk_static_material.h"
#include "vk_model_material.h"

namespace vk_level_textures {
namespace detail {

// One named LEVELTEX error, matching the DX12 loader's fail() grammar.
inline bool logError(const char* reason, const std::string& text = std::string()) {
    if (text.empty())
        Msg("LEVELTEX error %s", reason);
    else
        Msg("LEVELTEX error %s %s", reason, text.c_str());
    return false;
}

inline std::string toLowerAscii(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (const char c : in)
        out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    return out;
}

// The FS search appends ".dds", so a trailing ".dds" must not survive into the
// stored name. Backslashes stay; only ASCII case is folded.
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

inline std::string normalizeTextureName(const char* text) {
    return normalizeTextureName(text, text + std::strlen(text));
}

// First texture of a shader table entry in original case, extension stripped
// like CRender::fix_texture_name; the textures description scale keys keep the
// original spelling (CTexture::Preload passes cName unchanged).
inline std::string baseTextureOriginal(const std::string& full) {
    const size_t slash = full.find('/');
    const size_t start = slash == std::string::npos ? 0 : slash + 1;
    size_t end = full.find(',', start);
    if (end == std::string::npos)
        end = full.size();
    std::string name = full.substr(start, end - start);
    const size_t dot = name.find_last_of('.');
    if (dot != std::string::npos) {
        const std::string ext = toLowerAscii(name.substr(dot));
        if (ext == ".tga" || ext == ".dds" || ext == ".bmp" || ext == ".ogm")
            name.resize(dot);
    }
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

// ---- textures description scale ------------------------------------------------
// CTextureDescrMngr::GetScale (R4) is not available without R4 resources. The
// same inputs are read directly from FS in the manager's load order:
//   1. every *textures*.ltx [association] value "detail,scale,..." in
//      $game_textures$ (later files overwrite earlier ones);
//   2. the per-texture .thm detail record in $game_textures$, then $level$,
//      which overrides the LTX value exactly as CTextureDescrMngr::Load does.
// Missing entries keep the manager's 1.0 default. A malformed association or
// an unreadable THM override is not allowed to silently change a scale.

struct DescriptionScales {
    std::unordered_map<std::string, float> values;
};

inline bool readLtxScales(DescriptionScales& out) {
    FS_FileSet files;
    FS.file_list(files, fsgame::game_textures, FS_ListFiles | FS_RootOnly, "*textures*.ltx");
    for (const auto& file : files) {
        string_path path{};
        FS.update_path(path, fsgame::game_textures, file.name.c_str());
        const CInifile ini(path);
        if (!ini.section_exist("association"))
            continue;
        const auto& section = ini.r_section("association");
        for (const auto& entry : section.Ordered_Data) {
            const char* value = entry.second.c_str();
            if (!value)
                return logError("bad_texture_description", std::string("key=") + entry.first.c_str());
            const char* comma = std::strchr(value, ',');
            if (!comma || comma == value)
                return logError("bad_texture_description", std::string("key=") + entry.first.c_str());
            char* end = nullptr;
            const float scale = std::strtof(comma + 1, &end);
            if (end == comma + 1)
                return logError("bad_texture_description", std::string("key=") + entry.first.c_str());
            // Keep the value as parsed. A terrain base's bad scale is rejected
            // later by the exact DX12 bad_scale check; unrelated entries have
            // no effect, matching the manager's map.
            out.values[entry.first.c_str()] = scale;
        }
    }
    return true;
}

// THM chunk ids and detail flags (xrRender/ETextureParams.h, reproduced so the
// adapter does not include the renderer resource manager).
constexpr uint32_t kThmType = 0x0813;
constexpr uint32_t kThmTextureParam = 0x0812;
constexpr uint32_t kThmTextureType = 0x0814;
constexpr uint32_t kThmDetailExt = 0x0815;
constexpr uint32_t kThmDiffuseDetail = 1u << 23;
constexpr uint32_t kThmBumpDetail = 1u << 26;

// Same acceptance as CTextureDescrMngr::LoadTHMFile: a THM only supplies a
// scale for image/terrain/normal-map params with a non-empty detail name and
// the diffuse or bump detail flag. Valid means it supplies a scale (which the
// caller still range-checks); Invalid means the file exists but its required
// chunk structure is unusable, which must fail closed rather than silently
// fall back to a different scale.
enum class ThmScale { NotApplicable, Valid, Invalid };

inline ThmScale readThmScale(IReader& file, const char* key, float& scale) {
    if (file.find_chunk_thm(kThmType, key) < 4)
        return ThmScale::Invalid;
    (void)file.r_u32(); // THM_CHUNK_TYPE payload is not the STextureParams::type

    if (file.find_chunk_thm(kThmTextureParam, key) < 8)
        return ThmScale::Invalid;
    (void)file.r_u32(); // ETFormat fmt
    const uint32_t flags = file.r_u32();

    uint32_t type = 0; // STextureParams::ttImage after Clear()
    if (file.find_chunk_thm(kThmTextureType, key) >= 4)
        type = file.r_u32();
    if (type != 0 && type != 3 && type != 4) // ttImage, ttNormalMap, ttTerrain
        return ThmScale::NotApplicable;
    if ((flags & (kThmDiffuseDetail | kThmBumpDetail)) == 0)
        return ThmScale::NotApplicable;

    const size_t detailBytes = file.find_chunk_thm(kThmDetailExt, key);
    if (detailBytes == 0)
        return ThmScale::NotApplicable; // Load() leaves detail_name empty
    if (detailBytes < 5)
        return ThmScale::Invalid;
    bool named = false;
    size_t used = 0;
    for (;;) {
        if (used >= detailBytes)
            return ThmScale::Invalid;
        const uint8_t c = file.r_u8();
        ++used;
        if (c == 0)
            break;
        named = true;
    }
    if (!named)
        return ThmScale::NotApplicable;
    if (detailBytes - used < 4)
        return ThmScale::Invalid;
    scale = file.r_float();
    return ThmScale::Valid;
}

// True only for an applicable THM scale; `invalid` reports a present but
// unusable THM so the caller can fail closed instead of silently using LTX.
inline bool findThmScale(const char* root, const std::string& name, float& scale, bool& invalid) {
    string_path path{};
    if (!FS.exist(path, root, name.c_str(), ".thm"))
        return false;
    IReader* file = FS.r_open(path);
    if (!file) {
        invalid = true;
        return false;
    }
    const ThmScale result = readThmScale(*file, name.c_str(), scale);
    FS.r_close(file);
    if (result == ThmScale::Invalid) {
        invalid = true;
        return false;
    }
    return result == ThmScale::Valid;
}

inline float descriptionScale(const DescriptionScales& scales, const std::string& name) {
    float scale = 1.f;
    const auto found = scales.values.find(name);
    if (found != scales.values.end())
        scale = found->second;
    float thm = 0.f;
    bool invalid = false;
    // FS_File names are lower-case, which is the key space of the manager's
    // m_detail_scalers. Match its case-sensitive GetScale lookup: a THM
    // override is visible only when the original-case base spelling is already
    // lower-case (the normal shipped-data case).
    if (name == toLowerAscii(name)) {
        if (findThmScale(fsgame::game_textures, name, thm, invalid))
            scale = thm;
        if (!invalid && findThmScale(fsgame::level, name, thm, invalid))
            scale = thm;
    }
    if (invalid)
        return std::numeric_limits<float>::quiet_NaN();
    return scale;
}

// ---- shader table and surface bindings ----------------------------------------

// One material per shader id; dense zero-based texture ids in deterministic
// first-appearance order across the whole table. The input is the original
// shader.raw string, not a renderer-populated catalog.
inline bool buildMaterials(const level_reader::Level& level, level_texture::Catalog& cat) {
    const std::vector<level_reader::Shader>& shaders = level.shaders;
    cat.materials.clear();
    cat.names.clear();
    cat.ready = false;
    std::unordered_map<std::string, uint32_t> nameToId;
    for (uint32_t shaderId = 0; shaderId < shaders.size(); ++shaderId) {
        level_texture::Material material{};
        const std::string& full = shaders[shaderId].raw;
        if (!full.empty()) {
            if (shaderId == 0)
                return logError("bad_shader_name", "shader=0");
            const size_t slash = full.find('/');
            if (slash == std::string::npos || slash == 0)
                return logError("bad_shader_name", "shader=" + std::to_string(shaderId));
            material.family = full.substr(0, slash);
            size_t pos = slash + 1;
            for (;;) {
                const size_t comma = full.find(',', pos);
                const size_t end = comma == std::string::npos ? full.size() : comma;
                if (end == pos)
                    return logError("bad_texture_name", "shader=" + std::to_string(shaderId));
                const std::string texture =
                    normalizeTextureName(full.data() + pos, full.data() + end);
                if (texture.empty())
                    return logError("bad_texture_name", "shader=" + std::to_string(shaderId));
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
    return true;
}

// Builds the level_surface bindings for every shader id from the real
// shaders.ltx section of the shader family. Terrain families
// levels\l01_escape_*: image 0 is the base from the shader table texture list,
// image 1 '<base>_mask', images 2..5 the section's r2_r/g/b/a channels, scale is
// the textures description scale of the base. Cutout families
// (def_shaders\def_aref_noblend, flora\leaf_wave): alphaRef from the section's
// alpha_ref over 255, or the documented 0.5 fallback. In foliage mode the tree
// families flora\trunk_wave and def_shaders\def_objects_lod additionally bind
// as Base. All other families stay Diagnostic.
inline bool buildSurfaceBindings(const level_reader::Level& level, bool foliage,
                                 level_texture::Catalog& tex, level_surface::Catalog& surf) {
    const std::vector<level_reader::Shader>& shaders = level.shaders;
    surf.ready = false;
    surf.materials.clear();
    surf.foliage = foliage;

    string_path path{};
    if (shaders.empty() || tex.materials.size() != shaders.size())
        return logError("bad_shader_table");
    if (!FS.exist(path, fsgame::game_data, "shaders.ltx"))
        return logError("shaders_ltx_missing");
    const CInifile ini(path);

    DescriptionScales scales;
    if (!readLtxScales(scales))
        return false;
    std::unordered_map<std::string, float> scaleCache;

    std::unordered_map<std::string, uint32_t> nameToId;
    nameToId.reserve(tex.names.size());
    for (uint32_t id = 0; id < tex.names.size(); ++id)
        nameToId.emplace(tex.names[id], id);
    // Extras append after the original inventory; dedup is first use by shader
    // id then slot because the loop below runs in exactly that order.
    const auto imageId = [&](const std::string& name, uint32_t& out) {
        const auto found = nameToId.find(name);
        if (found != nameToId.end()) {
            out = found->second;
            return;
        }
        out = static_cast<uint32_t>(tex.names.size());
        tex.names.push_back(name);
        nameToId.emplace(name, out);
    };

    surf.materials.assign(shaders.size(), level_surface::Binding{});
    // Reserved shader 0 never gets a real binding: its image slots stay an
    // invalid id so resolve() rejects any attempt loudly.
    constexpr uint32_t unbound = 0xFFFFFFFFu;
    for (uint32_t slot = 0; slot < 6; ++slot)
        surf.materials[0].images[slot] = unbound;

    for (uint32_t shaderId = 1; shaderId < shaders.size(); ++shaderId) {
        const level_texture::Material& material = tex.materials[shaderId];
        if (material.textures.empty())
            return logError("bad_material", "shader=" + std::to_string(shaderId));
        const uint32_t base = material.textures[0];
        if (base >= tex.names.size())
            return logError("bad_binding", "shader=" + std::to_string(shaderId));
        const std::string family = toLowerAscii(material.family);

        level_surface::Binding binding{};
        binding.images[0] = base;
        if (family == "default" || family == "def_shaders\\def_vertex")
            binding.kind = level_surface::Kind::Base;
        else if (family.rfind("levels\\l01_escape_", 0) == 0)
            binding.kind = level_surface::Kind::Terrain;
        else if (foliage &&
                 (family == "flora\\trunk_wave" || family == "def_shaders\\def_objects_lod"))
            binding.kind = level_surface::Kind::Base;
        else if (family == "def_shaders\\def_aref_noblend" || family == "flora\\leaf_wave")
            binding.kind = level_surface::Kind::Cutout;

        if (binding.kind == level_surface::Kind::Terrain) {
            const char* section = family.c_str();
            if (!ini.section_exist(section))
                return logError("shader_section_missing",
                               "shader=" + std::to_string(shaderId) + " family=" + material.family);

            const std::string baseName = baseTextureOriginal(shaders[shaderId].raw);
            float scale = 1.f;
            const auto cached = scaleCache.find(baseName);
            if (cached != scaleCache.end()) {
                scale = cached->second;
            } else {
                scale = descriptionScale(scales, baseName);
                scaleCache.emplace(baseName, scale);
            }
            if (!std::isfinite(scale) || scale <= 0.f) {
                char text[96];
                std::snprintf(text, sizeof(text), "shader=%u scale=%.9g", shaderId, scale);
                return logError("bad_scale", text);
            }
            binding.scale = scale;

            std::string mask = tex.names[base];
            mask += "_mask";
            uint32_t maskId = 0;
            imageId(mask, maskId);
            binding.images[1] = maskId;
            static const char* const detailKeys[4] = {"r2_r", "r2_g", "r2_b", "r2_a"};
            for (uint32_t channel = 0; channel < 4; ++channel) {
                if (!ini.line_exist(section, detailKeys[channel]))
                    return logError("shader_key_missing",
                                   "shader=" + std::to_string(shaderId) + " key=" + detailKeys[channel]);
                const char* value = ini.r_string(section, detailKeys[channel]);
                if (!value) {
                    return logError("shader_key_missing",
                                   "shader=" + std::to_string(shaderId) + " key=" + detailKeys[channel]);
                }
                const std::string name = normalizeTextureName(value);
                if (name.empty()) {
                    return logError("shader_key_missing",
                                   "shader=" + std::to_string(shaderId) + " key=" + detailKeys[channel]);
                }
                uint32_t detailId = 0;
                imageId(name, detailId);
                binding.images[2 + channel] = detailId;
            }
        } else {
            for (uint32_t slot = 1; slot < 6; ++slot)
                binding.images[slot] = base;
            binding.scale = 1.f;
            if (binding.kind == level_surface::Kind::Cutout) {
                // Reduced profile fallback: no alpha_ref in the section.
                binding.alphaRef = 0.5f;
                if (ini.section_exist(family.c_str()) && ini.line_exist(family.c_str(), "alpha_ref")) {
                    const char* value = ini.r_string(family.c_str(), "alpha_ref");
                    if (!value)
                        return logError("bad_alpha_ref",
                                       "shader=" + std::to_string(shaderId) + " value=");
                    char* end = nullptr;
                    const long ref = std::strtol(value, &end, 10);
                    if (end == value || ref < 0 || ref > 255)
                        return logError("bad_alpha_ref",
                                       "shader=" + std::to_string(shaderId) + " value=" + value);
                    binding.alphaRef = static_cast<float>(ref) / 255.f;
                }
            }
        }
        surf.materials[shaderId] = binding;
    }

    // Belt and braces: every non-reserved binding must reference decoded images
    // only and carry finite, in-range values; resolve() re-checks at draw time.
    for (uint32_t shaderId = 1; shaderId < shaders.size(); ++shaderId) {
        const level_surface::Binding& b = surf.materials[shaderId];
        bool ok = std::isfinite(b.scale) && b.scale > 0.f && std::isfinite(b.alphaRef) &&
                  b.alphaRef >= 0.f && b.alphaRef <= 1.f;
        for (const uint32_t id : b.images)
            ok = ok && id < tex.names.size();
        if (!ok)
            return logError("bad_binding", "shader=" + std::to_string(shaderId));
    }
    return true;
}

} // namespace detail

// Loads every texture named by level.shaders[].raw in first-appearance order,
// then (surface) the terrain/cutout extras. Sink contract:
//   bool begin(uint32_t count, const level_texture::Sampler&);
//   bool upload(const level_texture::Image&, uint64_t& verifiedHash);
//   bool end();
// upload() must copy the borrowed mip data before returning. nativePath=true
// emits native=1 in the LEVELTEX begin marker and fills the verified hex from
// verifiedHash; any other sink leaves verifiedHash=0 and the marker keeps '-'
// (no GPU verification is claimed off the native path).
template<class Sink>
bool load(const level_reader::Level& level, bool surface, bool foliage, Sink& sink,
          bool staticInputs = false, bool modelInputs = false) {
    static_assert(std::is_same_v<decltype(Sink::nativePath), const bool>,
        "sink must declare static constexpr bool nativePath");
    auto& cat = level_texture::instance();
    auto& surf = level_surface::instance();
    cat = level_texture::Catalog{};
    surf = level_surface::Catalog{};

    const auto failLoad = [&](const char* reason, const std::string& text = std::string()) {
        sink.reset();
        vk_model_material::unload();  // release model generation before static unload
        vk_static_material::unload(); // a failed generation never keeps a description manager
        cat = level_texture::Catalog{};
        surf = level_surface::Catalog{};
        return detail::logError(reason, text);
    };

    // M3 foliage is valid only on top of an enabled surface pairing; a bare
    // foliage request is an invalid mode, never a fallback.
    if (foliage && !surface) {
        Msg("LEVELTEX error foliage_without_surface_pairing");
        return false;
    }
    if (modelInputs && !staticInputs)
        return failLoad("model_without_static");
    if (level.shaders.empty())
        return failLoad("bad_shader_table");
    if (!detail::buildMaterials(level, cat))
        return false;
    if (surface && !detail::buildSurfaceBindings(level, foliage, cat, surf)) {
        vk_model_material::unload();
        vk_static_material::unload();
        cat = level_texture::Catalog{};
        surf = level_surface::Catalog{};
        return false;
    }

    // N7 M1 -level_static_inputs gate (both backends share this template): after
    // the surface bindings and BEFORE the sink learns the image count, so the
    // resolver appends its consumed names after the stock inventory and every
    // existing texture id stays put. init() reads the REAL rule flags and
    // validate() the REAL live parameter words; on any failure the generation
    // is unloaded, both catalogs reset and false returned (fail closed, no
    // fallback). No D3D anywhere on this path.
    if (staticInputs) {
        vk_static_material::Params params;
        params.detailBumpEnabled = ps_r2_ls_flags.test(R2FLAG_DETAIL_BUMP) != FALSE;
        params.terrainParallax = ps_r2_ls_flags_ext.test(R2FLAGEXT_TERRAIN_PARALLAX) != FALSE;
        params.tessellation = Sink::nativePath
            ? (ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION) != FALSE)
            : (RImplementation.o.dx11_enable_tessellation != 0);
        std::string staticError;
        if (!vk_static_material::init(level, params, cat, staticError)) {
            // init logged one LEVELSTATIC error and restored cat.names itself.
            cat = level_texture::Catalog{};
            surf = level_surface::Catalog{};
            return false;
        }
        level_static_material::LiveParams live;
        live.floraDry = ps_ssfx_florafixes_1.z;
        live.floraWet = ps_ssfx_florafixes_1.w;
        live.parallaxHeight = ps_r2_df_parallax_h;
        live.pom[0] = ps_ssfx_pom.x;
        live.pom[1] = ps_ssfx_pom.y;
        live.pom[2] = ps_ssfx_pom.z;
        live.pom[3] = ps_ssfx_pom.w;
        live.steepParallaxActive = ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX) != FALSE;
        live.pomRefine = ps_ssfx_pom_refine != 0;
        std::string validateError;
        if (!vk_static_material::validate(live, validateError)) {
            vk_static_material::unload();
            cat = level_texture::Catalog{};
            surf = level_surface::Catalog{};
            return detail::logError("static_validate", validateError);
        }
        // Pathless per-generation counters plus the catalog digest, logged
        // independently on each backend through this shared template.
        const auto& g = vk_static_material::generation();
        level_catalog::Fnv1a64 digest;
        for (const std::string& name : cat.names)
            digest.updateStringWithNul(name.c_str());
        char digestHex[17];
        level_catalog::Fnv1a64::formatHex(digest.state, digestHex, sizeof(digestHex));
        Msg("LEVELSTATIC gate opaque=%u extra=%u unsupported=%u images=%u catalog=%u detail_bump=%u terrain_parallax=%u tess=%u steep=%u pom_refine=%u digest=%s",
            g.resolver.opaqueCount, g.resolver.extraCount, g.resolver.unsupportedCount,
            static_cast<uint32_t>(g.resolver.imageCount), static_cast<uint32_t>(cat.names.size()),
            params.detailBumpEnabled ? 1u : 0u, params.terrainParallax ? 1u : 0u,
            params.tessellation ? 1u : 0u, live.steepParallaxActive ? 1u : 0u,
            live.pomRefine ? 1u : 0u, digestHex);
        if (modelInputs) {
            vk_model_material::Params modelParams;
            modelParams.detailBumpEnabled = ps_r2_ls_flags.test(R2FLAG_DETAIL_BUMP) != FALSE;
            modelParams.tessellation = Sink::nativePath
                ? (ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION) != FALSE)
                : (RImplementation.o.dx11_enable_tessellation != 0);
            std::string modelError;
            if (!vk_model_material::init(level, modelParams, modelError)) {
                vk_model_material::unload();
                vk_static_material::unload();
                cat = level_texture::Catalog{};
                surf = level_surface::Catalog{};
                return false;
            }
        }
    }

    // .seq textures of static materials: R4 animates them, so load every frame now and give
    // each its own material row. A frame without a .dds is left out (Claude Sonnet 5.6).
    if (surface && Sink::nativePath) {
        const uint32_t rows = static_cast<uint32_t>(surf.materials.size());
        for (uint32_t material = 1; material < rows; ++material) {
            const uint32_t image = surf.materials[material].images[0];
            if (image >= cat.names.size())
                continue;
            const std::string base = cat.names[image];
            string_path path{};
            if (!vk_ui_seq::usesSequence([&](const char* extension) {
                    return !!FS.exist(path, "$game_textures$", base.c_str(), extension);
                }))
                continue;
            vk_ui_seq::Sequence sequence;
            if (IReader* reader = FS.r_open(path)) {
                vk_ui_seq::parse({static_cast<const char*>(reader->pointer()), static_cast<size_t>(reader->length())},
                    sequence);
                FS.r_close(reader);
            }
            std::vector<std::string> frames;
            std::vector<uint32_t> ids;
            for (const std::string& frame : sequence.frames) {
                const std::string name = vk_ui_seq::textureName(frame);
                if (!FS.exist(path, "$level$", name.c_str(), ".dds") &&
                    !FS.exist(path, "$game_saves$", name.c_str(), ".dds") &&
                    !FS.exist(path, "$game_textures$", name.c_str(), ".dds"))
                    continue;
                uint32_t id = 0;
                while (id < cat.names.size() && cat.names[id] != name)
                    ++id;
                if (id == cat.names.size())
                    cat.names.push_back(name);
                frames.push_back(frame);
                ids.push_back(id);
            }
            sequence.frames = std::move(frames);
            if (level_surface_anim::add(surf.materials, surf.animated, material, image, sequence, ids))
                Msg("LEVELTEX sequence material=%u name=[%s] frames=%u ms=%u cycled=%u", material, base.c_str(),
                    static_cast<unsigned>(ids.size()), sequence.msPerFrame, sequence.cycled ? 1u : 0u);
        }
    }

    // smp_base: fixed wrap xyz aniso min/mag/mip, driven by the console filter
    // parameters like dx10SamplerStateCache.
    level_texture::Sampler sampler{};
    const int anisotropy = ps_r__tf_Anisotropic;
    sampler.anisotropy = anisotropy < 1 ? 1u : (anisotropy > 16 ? 16u : static_cast<uint32_t>(anisotropy));
    sampler.mipBias = ps_r__tf_Mipbias;
    cat.sampler = sampler;

    Msg("LEVELTEX begin native=%u shaders=%u textures=%u aniso=%u bias=%g",
        Sink::nativePath ? 1u : 0u,
        static_cast<uint32_t>(level.shaders.size()), static_cast<uint32_t>(cat.names.size()),
        sampler.anisotropy, sampler.mipBias);

    if (!cat.names.empty() &&
        !sink.begin(static_cast<uint32_t>(cat.names.size()), sampler))
        return failLoad("begin_failed");

    uint64_t totalBytes = 0;
    uint64_t totalMips = 0;
    for (uint32_t id = 0; id < cat.names.size(); ++id) {
        const std::string& name = cat.names[id];
        string_path path{};
        if (!FS.exist(path, "$level$", name.c_str(), ".dds") &&
            !FS.exist(path, "$game_saves$", name.c_str(), ".dds") &&
            !FS.exist(path, "$game_textures$", name.c_str(), ".dds"))
            return failLoad("missing_file", "name=" + name);
        IReader* file = FS.r_open(path);
        if (!file)
            return failLoad("open_failed", "name=" + name);

        // Same exact library call and flags as CRender::texture_load; decoded
        // metadata is kept as-is (no compressed rounding, no sRGB inference).
        DirectX::TexMetadata meta{};
        DirectX::ScratchImage scratch{};
        const HRESULT hr = DirectX::LoadFromDDSMemory(
            reinterpret_cast<const uint8_t*>(file->pointer()), file->length(),
            DirectX::DDS_FLAGS_PERMISSIVE, &meta, scratch);
        if (FAILED(hr)) {
            FS.r_close(file);
            return failLoad("decode_failed",
                            "name=" + name + " hr=" + std::to_string(static_cast<long long>(hr)));
        }

        // Nonzero 2D only, exactly one slice, bounded dimensions and a complete
        // mip chain exactly as reported by the decoder.
        level_texture::Image image{};
        image.id = id;
        if (meta.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || meta.arraySize != 1 ||
            meta.depth != 1 || meta.width == 0 || meta.height == 0 ||
            meta.width > level_texture::maxDimension || meta.height > level_texture::maxDimension ||
            meta.mipLevels == 0 || scratch.GetImageCount() != meta.mipLevels) {
            FS.r_close(file);
            return failLoad("bad_shape", "name=" + name);
        }
        const DirectX::Image* srcImages = scratch.GetImages();
        if (!srcImages) {
            FS.r_close(file);
            return failLoad("bad_shape", "name=" + name);
        }
        image.width = static_cast<uint32_t>(meta.width);
        image.height = static_cast<uint32_t>(meta.height);
        image.format = detail::mapFormat(meta.format);
        if (image.format == level_texture::Format::Invalid) {
            FS.r_close(file);
            return failLoad("bad_format",
                            "name=" + name + " format=" +
                                std::to_string(static_cast<uint32_t>(meta.format)));
        }
        image.mips.reserve(meta.mipLevels);
        for (size_t i = 0; i < meta.mipLevels; ++i) {
            const DirectX::Image& src = srcImages[i];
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
            return failLoad("inspect_failed", "name=" + name);
        }

        char sourceHex[17];
        char verifiedHex[17] = "-";
        level_catalog::Fnv1a64::formatHex(sourceHash, sourceHex, sizeof(sourceHex));
        uint64_t verifiedHash = 0;
        if (!sink.upload(image, verifiedHash)) {
            FS.r_close(file);
            return failLoad("upload_failed", "name=" + name);
        }
        // Only the native path is readback-verified; off it the sink leaves
        // verifiedHash=0 and the marker keeps the literal '-'.
        if constexpr (Sink::nativePath)
            level_catalog::Fnv1a64::formatHex(verifiedHash, verifiedHex, sizeof(verifiedHex));

        Msg("LEVELTEX image %u %s %s %u %u %u %llu %s %s", id, name.c_str(),
            level_texture::formatName(image.format), image.width, image.height,
            static_cast<uint32_t>(image.mips.size()), static_cast<unsigned long long>(bytes),
            sourceHex, verifiedHex);
        totalBytes += bytes;
        totalMips += image.mips.size();

        FS.r_close(file);
    }
    if (!sink.end())
        return failLoad("end_failed");

    cat.ready = true;
    Msg("LEVELTEX ready %u %llu %llu", static_cast<uint32_t>(cat.names.size()),
        static_cast<unsigned long long>(totalMips), static_cast<unsigned long long>(totalBytes));

    // Surface mode goes live only after every image (original inventory plus
    // extras) decoded and uploaded cleanly; then one marker per shader id in
    // order documents the bindings the adapters resolve against.
    if (surface) {
        surf.ready = true;
        for (uint32_t shaderId = 1; shaderId < surf.materials.size(); ++shaderId) {
            const level_surface::Binding& b = surf.materials[shaderId];
            Msg("LEVELMAT bind %u %u %u %u %u %u %u %u %.9g %.9g", shaderId,
                static_cast<uint32_t>(b.kind), b.images[0], b.images[1], b.images[2], b.images[3],
                b.images[4], b.images[5], b.scale, b.alphaRef);
        }
    }
    return true;
}

// Clears the shared level-lifetime catalogs. The Sink's backend resources are
// owned and released by the caller, not by this engine-side adapter.
inline void unload() {
    vk_model_material::unload();  // release model generation before static unload
    vk_static_material::unload(); // generation lifetime ends with the level (incl. partial failure)
    auto& cat = level_texture::instance();
    if (cat.ready)
        Msg("LEVELTEX unload %u", static_cast<uint32_t>(cat.names.size()));
    cat = level_texture::Catalog{};
    level_surface::instance() = level_surface::Catalog{};
}

} // namespace vk_level_textures