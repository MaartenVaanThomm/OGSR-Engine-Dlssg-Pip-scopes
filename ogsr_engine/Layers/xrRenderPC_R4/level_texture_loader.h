#pragma once
#include "../../Include/r5_diag_gate.h"
// N4 M1/M2 level texture loader, R4 side. Included from R4 translation units
// after stdafx.h / r4.h. Reads the level shader table texture lists already
// collected in level_catalog::instance(), resolves every referenced DDS through
// the engine FS ($level$, $game_saves$, $game_textures$) and decodes it with
// the same DirectXTex call as CRender::texture_load, fills the shared
// level_texture::instance() catalog and logs LEVELTEX lines. In native runs the
// decoded images are uploaded through r5::texture* with readback verification.
// Texture failures never FATAL: the first failure emits one named LEVELTEX
// error and stops the load.
// N4 M2 adds the static surface mode, gated by the exact case-sensitive argv
// -level_surface on top of an enabled M1 -level_materials pairing: every
// non-reserved shader id gets a level_surface binding (Base/Terrain/Cutout/
// Diagnostic) from shaders.ltx or the corresponding loaded binary blender.
// Binary OGSR library support by GPT-6.3 Astra (Codex).
// Terrain detail slots (r2_r/g/b/a) and the cutout alpha_ref come from that
// section; the terrain scale is the textures description scale of the base as
// in CTexture::Preload. Extra image names (terrain mask and detail channels)
// are appended after the original inventory, deduped first use by shader id
// then slot, and decoded/uploaded by the same LEVELTEX loop. In the R4
// live_control surface variant the decoded images go to the control texture
// factory (r4surface, r4_surface_textures.h, owned by the control adapter);
// native keeps the existing r5 API for all images. After LEVELTEX ready the
// loader marks level_surface::instance() ready and logs one LEVELMAT bind
// marker per shader id in order; on level unload all surface catalog state is
// cleared. Any surface error stops the load with LEVELTEX error, never a
// silent fallback to the texture-only or N3 modes.
// N4 M3 adds the static-tree foliage mode, gated by the exact case-sensitive
// argv -level_foliage on top of an enabled surface pairing; foliage requested
// without that pairing is an invalid mode and stops the load with a LEVELTEX
// error instead of falling back. The flag is stored in
// level_surface::instance().foliage (cleared naturally on unload with the
// whole catalog) and only changes the material mapping: the tree shader
// families flora\trunk_wave and def_shaders\def_objects_lod bind as Base
// (alpha_blend=false) in foliage mode, while flora\leaf_wave keeps its
// Cutout binding with the same alpha-ref rules as before. Tree draws resolve
// through level_surface::resolve with the 32-byte tree layout (Short4
// TEXCOORD0 at 24); adapters distinguish them via the view tree batches.
// N7 M1 adds the static gloss step (level_gloss_loader.h, load side): under
// the deferred lighting arm (level_lighting_bridge active + deferred) every
// recognized deferred pass0 (HQ E[0] and LQ E[1], iPriority/2 == 0)
// contributes its required stage texture names to the catalog after the
// surface bindings, so the same LEVELTEX loop decodes them; D binds one
// level_gloss::Binding per accepted group through level_gloss_loader::bind.
// Success logs nothing; any failed lookup stops the load with one LEVELTEX
// error from the gloss loader.
// Author: GLM-5.3-flash (T3 Code)

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cmath>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include "level_interactive.h"
#include <vector>

#include <DirectXTex.h>
#include <shellapi.h>

#include "../../Include/level_catalog.h"
#include "../../Include/level_surface.h"
#include "../../Include/level_texture.h"
#include "../../Include/texture_meta.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/dxRenderDeviceRender.h"
#include "../xrRenderDX10/r5_texture_upload.h"
#include "level_gloss_loader.h"
#include "level_lighting_bridge.h"
#include "r4_surface_textures.h"

extern ENGINE_API bool g_r5_native;
extern ENGINE_API int g_current_renderer;

namespace level_texture_loader {

struct State {
    bool parsed = false;
    bool enabled = false;   // exact -level_materials mode pairing seen
    bool native = false;    // -r5_native -level_live variant
    bool surface = false;   // exact -level_surface seen; M2 needs it on top of enabled
    bool foliage = false;   // exact -level_foliage seen; M3 needs it on top of an enabled surface pairing
};

inline State& state() {
    static State s;
    return s;
}

// M2 surface mode: -level_surface plus an enabled M1 pairing.
inline bool surfaceActive() {
    const State& s = state();
    return s.enabled && s.surface;
}

// M3 foliage mode: -level_foliage plus an enabled surface pairing.
inline bool foliageActive() {
    return surfaceActive() && state().foliage;
}

inline void initOnce() {
    State& s = state();
    if (s.parsed)
        return;
    s.parsed = true;

    int argc = 0;
    LPWSTR* argv = r5_diag_gate::argv(&argc);
    if (!argv)
        return;
    bool materials = false, live = false, control = false, catalog = false, surface = false,
        foliage = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-level_materials") == 0)
            materials = true;
        else if (std::wcscmp(argv[i], L"-level_live") == 0)
            live = true;
        else if (std::wcscmp(argv[i], L"-level_live_control") == 0)
            control = true;
        else if (std::wcscmp(argv[i], L"-level_catalog") == 0)
            catalog = true;
        else if (std::wcscmp(argv[i], L"-level_surface") == 0)
            surface = true;
        else if (std::wcscmp(argv[i], L"-level_foliage") == 0)
            foliage = true;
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
    s.surface = surface;
    s.foliage = foliage;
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

inline std::string normalizeTextureName(const char* text) {
    return normalizeTextureName(text, text + std::strlen(text));
}

inline std::string toLowerAscii(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (const char c : in)
        out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    return out;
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

// Builds the level_surface bindings for every shader id from the real
// shaders.ltx section of the shader family, opened through the same
// fsgame::game_data FS lookup as CResourceManager::OnDeviceCreate (CInifile
// lowercases section names on load, so family queries are folded; line keys
// are matched exactly as spelled in the file). Terrain follows the loaded
// B_BmmD class in both libraries. Image 0 is the base from the texture list,
// image 1 '<base>_mask', images 2..5 the section's r2_r/g/b/a channels, scale
// is the textures description scale of the base exactly as CTexture::Preload
// reads it. Cutout families (def_shaders\def_aref_noblend, flora\leaf_wave):
// alphaRef from the section's alpha_ref over 255, or the documented 0.5
// fallback of this reduced profile when the section defines none. In the M3
// foliage mode the tree families flora\trunk_wave and
// def_shaders\def_objects_lod additionally bind as Base (alpha_blend=false),
// and the catalog foliage flag is stored with the bindings. All other
// families render Diagnostic; plain base shaders only carry the base image.
// Extra image names are appended after the original inventory names, deduped
// first use by shader id then slot, so the LEVELTEX loop below decodes and
// uploads them too. Returns false after one LEVELTEX error; the caller stops
// the whole load, keeping level_surface not ready.
inline bool buildSurfaceBindings(const std::vector<std::string>& shaders) {
    level_surface::Catalog& surf = level_surface::instance();
    surf.ready = false;
    surf.materials.clear();
    surf.foliage = foliageActive();

    string_path path{};
    // Match OnDeviceCreate precedence. With shaders.xr, use the same SaveIni
    // implementation as the exporter, without writing into the installation.
    const bool textLibrary = FS.exist(path, fsgame::game_data, "shaders.ltx");
    CInifile ini(textLibrary ? path : nullptr, textLibrary, textLibrary, FALSE);

    level_texture::Catalog& tex = level_texture::instance();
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
    // invalid id so resolve() rejects any attempt loudly instead of drawing a
    // fabricated material.
    constexpr uint32_t unbound = 0xFFFFFFFFu;
    for (uint32_t slot = 0; slot < 6; ++slot)
        surf.materials[0].images[slot] = unbound;

    for (uint32_t shaderId = 1; shaderId < shaders.size(); ++shaderId) {
        const level_texture::Material& material = tex.materials[shaderId];
        if (material.textures.empty()) {
            Msg("LEVELTEX error bad_material shader=%u", shaderId);
            return false;
        }
        const uint32_t base = material.textures[0];
        const std::string family = toLowerAscii(material.family);

        level_surface::Binding binding{};
        binding.images[0] = base;
        if (family == "default" || family == "def_shaders\\def_vertex")
            binding.kind = level_surface::Kind::Base;
        else if (DEV->IsTerrainBlender(family.c_str()))
            binding.kind = level_surface::Kind::Terrain;
        else if (foliageActive() &&
            (family == "flora\\trunk_wave" || family == "def_shaders\\def_objects_lod"))
            // M3 foliage only: opaque tree trunk / LOD-object shaders surface
            // as Base; outside foliage they stay Diagnostic.
            binding.kind = level_surface::Kind::Base;
        else if (family == "def_shaders\\def_aref_noblend" || family == "flora\\leaf_wave")
            binding.kind = level_surface::Kind::Cutout;

        if (!textLibrary && (binding.kind == level_surface::Kind::Terrain ||
                binding.kind == level_surface::Kind::Cutout) &&
            !ini.section_exist(family.c_str()) && !DEV->DescribeBlender(family.c_str(), ini)) {
            Msg("LEVELTEX error blender_missing shader=%u family=%s", shaderId, family.c_str());
            return false;
        }
        if (binding.kind == level_surface::Kind::Terrain) {
            const char* section = family.c_str();
            if (!ini.section_exist(section)) {
                Msg("LEVELTEX error shader_section_missing shader=%u family=%s", shaderId,
                    material.family.c_str());
                return false;
            }
            // Same call as CTexture::Preload (dx10SH_Texture.cpp) for the base.
            const float scale =
                DEV->m_textures_description.GetScale(shared_str(baseTextureOriginal(shaders[shaderId]).c_str()));
            if (!std::isfinite(scale) || scale <= 0.f) {
                Msg("LEVELTEX error bad_scale shader=%u scale=%.9g", shaderId, scale);
                return false;
            }
            binding.scale = scale;
            Msg("LEVELTERRAIN %u %s %.9g", shaderId, family.c_str(), scale);

            std::string mask = tex.names[base];
            mask += "_mask";
            uint32_t maskId = 0;
            imageId(mask, maskId);
            binding.images[1] = maskId;
            static const char* const detailKeys[4] = {"r2_r", "r2_g", "r2_b", "r2_a"};
            for (uint32_t channel = 0; channel < 4; ++channel) {
                if (!ini.line_exist(section, detailKeys[channel])) {
                    Msg("LEVELTEX error shader_key_missing shader=%u key=%s", shaderId,
                        detailKeys[channel]);
                    return false;
                }
                const std::string name = normalizeTextureName(ini.r_string(section, detailKeys[channel]));
                if (name.empty()) {
                    Msg("LEVELTEX error shader_key_missing shader=%u key=%s", shaderId,
                        detailKeys[channel]);
                    return false;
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
                    char* end = nullptr;
                    const long ref = std::strtol(value, &end, 10);
                    if (end == value || ref < 0 || ref > 255) {
                        Msg("LEVELTEX error bad_alpha_ref shader=%u value=%s", shaderId, value);
                        return false;
                    }
                    binding.alphaRef = static_cast<float>(ref) / 255.f;
                }
            }
        }
        surf.materials[shaderId] = binding;
    }

    // Belt and braces: every non-reserved binding must reference decoded
    // images only and carry finite, in-range values; resolve() re-checks at
    // draw time.
    for (uint32_t shaderId = 1; shaderId < shaders.size(); ++shaderId) {
        const level_surface::Binding& b = surf.materials[shaderId];
        bool ok = std::isfinite(b.scale) && b.scale > 0.f && std::isfinite(b.alphaRef) && b.alphaRef >= 0.f &&
            b.alphaRef <= 1.f;
        for (const uint32_t id : b.images)
            ok = ok && id < tex.names.size();
        if (!ok) {
            Msg("LEVELTEX error bad_binding shader=%u", shaderId);
            return false;
        }
    }
    return true;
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
// level catalog shader table is complete by then. The live shader objects
// arrive explicitly from r4_loader.cpp (CRender::Shaders) for the gloss
// step below.
inline void load(const xr_vector<ref_shader>& renderShaders) {
    initOnce();
    State& s = state();
    // M3 foliage is valid only on top of an enabled surface pairing; a bare
    // -level_foliage is an invalid mode and must fail loudly, never fall back.
    if (s.foliage && !surfaceActive()) {
        Msg("LEVELTEX error foliage_without_surface_pairing");
        return;
    }
    if (!s.enabled)
        return;

    auto& cat = level_texture::instance();
    // A previous level's gloss map must never survive into this load: the
    // gloss step below only runs under the deferred arm, so clear it up
    // front for every load, not just on the gloss path.
    level_gloss_loader::unload();
    bool failed = false;
    auto fail = [&failed](const char* reason, const std::string& detail) {
        if (failed)
            return;
        failed = true;
        // Any later DDS/decode/upload failure must also retire the gloss
        // state collected above: bind() additionally requires cat.ready,
        // but the map itself must not be retained past a poisoned load.
        level_gloss_loader::unload();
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

    // M2 surface bindings extend the catalog with the per-shader material data
    // and the extra terrain image names; extras ride the same LEVELTEX loop.
    if (s.enabled && s.surface && !buildSurfaceBindings(shaders))
        return;

    // N7 M1 gloss: every recognized deferred pass0's required stage textures
    // join the catalog after the surface bindings, so the same LEVELTEX loop
    // below decodes and uploads them before textureBegin. Gated on the
    // deferred lighting arm; the shader table comes from r4_loader.cpp.
    // Success logs nothing; failure already logged once by the gloss loader.
    if (level_lighting_bridge::active() && level_lighting_bridge::state().deferred &&
        !level_gloss_loader::load(renderShaders))
        return;

    // smp_base: fixed wrap xyz aniso min/mag/mip, driven by the console filter
    // parameters like dx10SamplerStateCache.
    level_texture::Sampler sampler{};
    const int anisotropy = ps_r__tf_Anisotropic;
    sampler.anisotropy = anisotropy < 1 ? 1u : (anisotropy > 16 ? 16u : static_cast<uint32_t>(anisotropy));
    sampler.mipBias = ps_r__tf_Mipbias;
    cat.sampler = sampler;

    // Animated (.seq) names: R4 (CTexture::apply_seq) shows the sequence, not the static file. The frames join
    // the image list and are uploaded once; lookups of the base id are redirected per frame. Native only.
    std::vector<level_texture::Animation> animations;
    if (s.native && level_interactive::nativeOnly()) { // hybrid keeps the static image (lead item 255)
        std::unordered_map<std::string, uint32_t> ids;
        const uint32_t named = static_cast<uint32_t>(cat.names.size());
        for (uint32_t id = 0; id < named; ++id)
            ids.emplace(cat.names[id], id);
        for (uint32_t id = 0; id < named; ++id) {
            const std::string name = cat.names[id];
            string_path path{};
            if (!FS.exist(path, "$level$", name.c_str(), ".seq") && !FS.exist(path, "$game_saves$", name.c_str(), ".seq") &&
                !FS.exist(path, "$game_textures$", name.c_str(), ".seq"))
                continue;
            texture_meta::Sequence sequence;
            texture_meta::readSequence(path, sequence);
            std::vector<std::string> frames;
            for (const std::string& line : sequence.frames) {
                std::string frame = normalizeTextureName(line.c_str());
                if (frame.size() >= 4 && frame.compare(frame.size() - 4, 4, ".tga") == 0)
                    frame.resize(frame.size() - 4);
                string_path file{};
                if (!FS.exist(file, "$level$", frame.c_str(), ".dds") && !FS.exist(file, "$game_saves$", frame.c_str(), ".dds") &&
                    !FS.exist(file, "$game_textures$", frame.c_str(), ".dds")) {
                    Msg("! LEVELTEX sequence %s missing frame %s: static image kept", name.c_str(), frame.c_str());
                    frames.clear();
                    break;
                }
                frames.push_back(frame);
            }
            // A frame the upload loop below would refuse keeps the static image (lead item 255).
            if (!level_texture::allFrames(frames, [&](const std::string& frame) {
                    string_path file{};
                    if (!FS.exist(file, "$level$", frame.c_str(), ".dds") && !FS.exist(file, "$game_saves$", frame.c_str(), ".dds") &&
                        !FS.exist(file, "$game_textures$", frame.c_str(), ".dds"))
                        return false;
                    IReader* reader = FS.r_open(file);
                    if (!reader)
                        return false;
                    DirectX::TexMetadata meta{};
                    DirectX::ScratchImage scratch{};
                    const bool usable = SUCCEEDED(DirectX::LoadFromDDSMemory(reinterpret_cast<const uint8_t*>(reader->pointer()),
                            reader->length(), DirectX::DDS_FLAGS_PERMISSIVE, &meta, scratch)) &&
                        meta.dimension == DirectX::TEX_DIMENSION_TEXTURE2D && meta.arraySize == 1 && meta.depth == 1 &&
                        meta.width != 0 && meta.height != 0 && meta.width <= level_texture::maxDimension &&
                        meta.height <= level_texture::maxDimension && meta.mipLevels != 0 &&
                        scratch.GetImageCount() == meta.mipLevels && mapFormat(meta.format) != level_texture::Format::Invalid;
                    FS.r_close(reader);
                    if (!usable)
                        Msg("! LEVELTEX sequence %s bad frame %s: static image kept", name.c_str(), frame.c_str());
                    return usable;
                }))
                continue;
            if (frames.empty() || sequence.msPerFrame == 0)
                continue;
            level_texture::Animation animation{id, sequence.msPerFrame, sequence.cycled, {}};
            for (const std::string& frame : frames) {
                const auto added = ids.emplace(frame, static_cast<uint32_t>(cat.names.size()));
                if (added.second)
                    cat.names.push_back(frame);
                animation.frames.push_back(added.first->second);
            }
            Msg("LEVELTEX sequence %u %s frames=%u ms=%u cycled=%u", id, name.c_str(),
                static_cast<uint32_t>(animation.frames.size()), animation.msPerFrame, animation.cycled ? 1u : 0u);
            animations.push_back(std::move(animation));
        }
    }

    Msg("LEVELTEX begin native=%u shaders=%u textures=%u aniso=%u bias=%g",
        s.native ? 1u : 0u,
        static_cast<uint32_t>(shaders.size()),
        static_cast<uint32_t>(cat.names.size()),
        sampler.anisotropy,
        sampler.mipBias);

    if (s.native && !cat.names.empty() && !r5::textureBegin(static_cast<uint32_t>(cat.names.size()), sampler)) {
        level_recover::latch().fatal();
        fail("begin_failed", "");
        return;
    }
    for (const level_texture::Animation& animation : animations) {
        if (!r5::textureSequence(animation)) {
            level_recover::latch().fatal();
            fail("sequence_failed", "id=" + std::to_string(animation.base));
            return;
        }
    }
    // R4 live_control surface variant: the control texture factory owns
    // independent D3D11 textures created from the decoded images below. Native
    // keeps the existing r5 API for every image, control texture-only keeps no
    // upload at all.
    if (!s.native && surfaceActive() && !r4surface::begin(static_cast<uint32_t>(cat.names.size()), sampler)) {
        level_recover::latch().fatal();
        fail("begin_failed", "");
        return;
    }

    uint64_t totalBytes = 0;
    uint64_t totalMips = 0;
    for (uint32_t id = 0; id < cat.names.size() && !failed; ++id) {
        const std::string& name = cat.names[id];
        string_path path{};
        bool placeholder = false;
        const std::string fileName = level_texture::textureFileName(name, [&](const char* n) {
            return FS.exist(path, "$level$", n, ".dds") || FS.exist(path, "$game_saves$", n, ".dds") ||
                FS.exist(path, "$game_textures$", n, ".dds");
        }, placeholder);
        if (fileName.empty() || (placeholder && !level_interactive::nativeOnly())) {
            fail("missing_file", "name=" + name);
            break;
        }
        if (placeholder) {
            static std::unordered_set<std::string> reported;
            if (reported.insert(name).second)
                Msg("! Can't find texture [%s]", name.c_str());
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
                level_recover::latch().fatal();
                fail("upload_failed", "name=" + name);
                break;
            }
            level_catalog::Fnv1a64::formatHex(verifiedHash, verifiedHex, sizeof(verifiedHex));
        } else if (surfaceActive()) {
            // Control surface: same decode loop, independent control textures
            // built from the decoded mips by the control texture factory.
            if (!r4surface::upload(image)) {
                FS.r_close(file);
                level_recover::latch().fatal();
                fail("upload_failed", "name=" + name);
                break;
            }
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
        level_recover::latch().fatal();
        fail("end_failed", "");
        return;
    }

    cat.ready = true;
    Msg("LEVELTEX ready %u %llu %llu", static_cast<uint32_t>(cat.names.size()),
        static_cast<unsigned long long>(totalMips), static_cast<unsigned long long>(totalBytes));

    // Surface mode goes live only after every image (original inventory plus
    // extras) decoded and uploaded cleanly; then one marker per shader id in
    // order documents the bindings the adapters resolve against.
    if (surfaceActive()) {
        level_surface::instance().ready = true;
        for (uint32_t shaderId = 1; shaderId < level_surface::instance().materials.size(); ++shaderId) {
            const level_surface::Binding& b = level_surface::instance().materials[shaderId];
            Msg("LEVELMAT bind %u %u %u %u %u %u %u %u %.9g %.9g", shaderId,
                static_cast<uint32_t>(b.kind), b.images[0], b.images[1], b.images[2], b.images[3],
                b.images[4], b.images[5], b.scale, b.alphaRef);
        }
    }
}

// Called from CRender::level_Unload after the LEVELCAT unload block (and after
// r5::levelUnload freed the native textures).
inline void unload() {
    const State& s = state();
    if (surfaceActive() && !s.native)
        r4surface::reset();
    auto& cat = level_texture::instance();
    if (cat.ready)
        Msg("LEVELTEX unload %u", static_cast<uint32_t>(cat.names.size()));
    cat = level_texture::Catalog{};
    // All surface catalog state is level-lifetime too and must not survive the
    // unload in any mode.
    level_surface::instance() = level_surface::Catalog{};
}

} // namespace level_texture_loader
