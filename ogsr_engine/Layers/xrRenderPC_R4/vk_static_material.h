#pragma once
// Vulkan native N7 M1 static material resolver (engine side, CPU only).
//
// Thin adapter around the portable core ogsr_engine/Include/level_static_material.h:
// it owns one CTextureDescrMngr per generation (Load() over the VFS at level
// load, explicit UnLoad() then destroy on failure and unload; the destructor
// alone only clears the scalers), wraps it and the shipped shaders.ltx
// (gamedata shaders.ltx through CInifile) in the core's two small source
// interfaces and hands the actual level chunk 2 shader table to
// level_static_material::build(). The core decides everything else: the real
// recorder/uber_deffer naming of both qualities, the reflected pixel stage
// layout, the gloss binding templates, the explicit extras and Unsupported
// dispositions, and exactly which texture names get appended to the level
// texture catalog. No D3D device, shader or texture object is created or
// required anywhere here (no DEV, no D3D headers, no shader compilation); no
// capture-derived input; no hardcoded draw lists.
//
// ---- the exact catalog hook (vk_level_textures.h, template load<Sink>) ----------
// Names must be appended BEFORE the sink learns the image count, so the
// resolver's names are decoded and uploaded with the stock ones and the stock
// ids never move. In vk_level_textures::load, immediately after
//
//     if (surface && !detail::buildSurfaceBindings(level, foliage, cat, surf)) { ... return false; }
//
// and before `level_texture::Sampler sampler{}` (that is, before the
// `LEVELTEX begin` Msg and before `sink.begin(cat.names.size(), sampler)`):
//
//     if (deferredStatic) {
//         vk_static_material::Params p = ...;   // R2 flags read by the caller
//         std::string err;
//         if (!vk_static_material::init(level, p, cat, err)) {   // appends to cat.names
//             cat = level_texture::Catalog{};                    // same reset the other
//             surf = level_surface::Catalog{};                   // failures use
//             return false;                                      // init logged LEVELSTATIC error
//         }
//     }
//
// failLoad(...) (its lambda) and vk_level_textures::unload() must also call
// vk_static_material::unload() so a failed or finished generation never keeps
// a description manager or stale ids. init() refuses a catalog that is already
// ready (names appended after the sink began would never be uploaded) and
// restores cat.names to its entry size on every failure.
//
// ---- per-draw API (no call sites yet) --------------------------------------------
//   select(shaderId, cdistSq, radius, parallaxRange, hud, q)  observation time, real dist_sqr
//   binding(shaderId, q, live, out)   accepted deferred draw; live = console values read now
//   material(shaderId, q, out)        shader material word of the quality
//   disposition(shaderId)             Opaque / Extra / Unsupported / Reserved
//   validate(live, error)             generation validation after init
// Every call returns a level_static_material::Status; only Ok writes out.
//
// Author: Mistral Vibe (mistral-large-4-0), 14 December 2026 (first version).
// Repaired and extended by Claude Sonnet 5.5 (claude-sonnet-5-5), 14 December
// 2026: thin adapter over the core, null-safe description access, shaders.ltx
// key guards, catalog hook with rollback, file existence gate, LEVELSTATIC
// markers. N7 M1 static material resolver, Vulkan N7 M1 engine worker.
// N7.1 tessellation flag source note by Gemini 4 Hydrogen (Medium), 14 December 2026.

#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "../../Include/level_reader.h"
#include "../../Include/level_static_material.h"
#include "../../Include/level_texture.h"
#include "../xrRender/TextureDescrManager.h"

namespace vk_static_material {

// Console state the caller reads once at generation init (the values
// level_static_material::RuleFlags documents). Live per-bind values travel as
// level_static_material::LiveParams instead.
struct Params {
    bool detailBumpEnabled = true; // ps_r2_ls_flags.test(R2FLAG_DETAIL_BUMP)
    bool terrainParallax = false;  // ps_r2_ls_flags_ext.test(R2FLAGEXT_TERRAIN_PARALLAX)
    bool tessellation = false;     // RImplementation.o.dx11_enable_tessellation (R4) or ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION) (native)
    bool checkFiles = true;        // appended names must exist as .dds like the texture loader needs
};

namespace detail {

inline void logError(const char* reason, const std::string& text = std::string()) {
    if (text.empty())
        Msg("LEVELSTATIC error %s", reason);
    else
        Msg("LEVELSTATIC error %s %s", reason, text.c_str());
}

// shared_str::c_str() is null for a default shared_str (a texture without a
// bump has exactly that), so every read goes through data(), which gives "".
inline std::string text(const shared_str& s) { return std::string(s.data()); }

// DescriptionSource over the generation's CTextureDescrMngr. Keys are
// interned shared_str exactly like the recorder's lookups.
class VfsDescription final : public level_static_material::DescriptionSource {
public:
    explicit VfsDescription(CTextureDescrMngr& mngr) : m_(mngr) {}

    std::string bumpName(const std::string& key) override { return text(m_.GetBumpName(shared_str(key.c_str()))); }
    float material(const std::string& key) override { return m_.GetMaterial(shared_str(key.c_str())); }
    float scale(const std::string& key) override { return m_.GetScale(shared_str(key.c_str())); }
    bool detailTexture(const std::string& key, std::string& out) override {
        LPCSTR res = nullptr;
        if (!m_.GetDetailTexture(shared_str(key.c_str()), res) || res == nullptr || res[0] == '\0')
            return false;
        out = res;
        return true;
    }
    void usage(const std::string& key, bool& diffuse, bool& bump) override {
        BOOL d = FALSE, b = FALSE; // the manager only writes them when an association exists
        m_.GetTextureUsage(shared_str(key.c_str()), d, b);
        diffuse = d != FALSE;
        bump = b != FALSE;
    }
    bool steepParallax(const std::string& key) override { return m_.UseSteepParallax(shared_str(key.c_str())) != FALSE; }

private:
    CTextureDescrMngr& m_;
};

// IniSource over the shipped shaders.ltx (CInifile folds section names).
class VfsIni final : public level_static_material::IniSource {
public:
    explicit VfsIni(const CInifile& ini) : ini_(ini) {}
    bool hasSection(const std::string& section) override { return ini_.section_exist(section.c_str()) != FALSE; }
    bool hasKey(const std::string& section, const char* key) override {
        return ini_.section_exist(section.c_str()) && ini_.line_exist(section.c_str(), key);
    }
    std::string value(const std::string& section, const char* key) override {
        LPCSTR v = ini_.r_string(section.c_str(), key);
        return v ? std::string(v) : std::string();
    }

private:
    const CInifile& ini_;
};

} // namespace detail

struct Generation {
    std::unique_ptr<CTextureDescrMngr> descr; // owned per generation, VFS loaded
    level_static_material::Resolver resolver;
    bool ready = false;
};

inline Generation& generation() {
    static Generation s_generation;
    return s_generation;
}

// Explicit unload: UnLoad() the description manager (the destructor alone
// clears the scalers only), destroy it and drop every resolved entry. Call at
// level unload and on every failure path of the level load.
inline void unload() {
    Generation& g = generation();
    if (g.descr)
        g.descr->UnLoad();
    g.descr.reset();
    g.resolver.clear();
    g.ready = false;
}

// Generation init at the vk_level_textures hook above. On success cat.names
// holds the stock names unchanged followed by exactly the names the bindings
// consume; on failure cat.names is back at its entry size, the generation is
// unloaded and one LEVELSTATIC error line is logged.
inline bool init(const level_reader::Level& level, const Params& params, level_texture::Catalog& cat,
                 std::string& error) {
    unload();
    const auto fail = [&](const std::string& tag) {
        error = tag;
        detail::logError(tag.c_str());
        unload();
        return false;
    };
    if (cat.ready)
        return fail("catalog_sealed"); // appended names would never be uploaded
    if (level.shaders.empty())
        return fail("bad_shader_table");

    string_path shadersPath{};
    if (!FS.exist(shadersPath, fsgame::game_data, "shaders.ltx"))
        return fail("shaders_ltx_missing");
    const CInifile ini(shadersPath);
    detail::VfsIni vfsIni(ini);
    level_static_material::LtxScripts scripts(vfsIni);

    Generation& g = generation();
    g.descr = std::make_unique<CTextureDescrMngr>();
    g.descr->Load(); // VFS: textures *.ltx plus every .thm of $game_textures$ and $level$
    detail::VfsDescription description(*g.descr);

    std::vector<std::string> raw;
    raw.reserve(level.shaders.size());
    for (const level_reader::Shader& shader : level.shaders)
        raw.push_back(shader.raw);

    level_static_material::RuleFlags flags;
    flags.detailBumpEnabled = params.detailBumpEnabled;
    flags.terrainParallax = params.terrainParallax;
    flags.tessellation = params.tessellation;

    const size_t stockCount = cat.names.size();
    std::string badFile;
    const auto gate = [&](const std::vector<std::string>& names) {
        if (!params.checkFiles)
            return true;
        for (size_t i = stockCount; i < names.size(); ++i) {
            string_path path{};
            if (!FS.exist(path, "$level$", names[i].c_str(), ".dds") &&
                !FS.exist(path, "$game_saves$", names[i].c_str(), ".dds") &&
                !FS.exist(path, "$game_textures$", names[i].c_str(), ".dds")) {
                badFile = names[i];
                return false;
            }
        }
        return true;
    };

    std::string buildError;
    if (!level_static_material::build(g.resolver, raw, scripts, description, flags, cat.names, buildError, gate)) {
        if (buildError == "commit_gate_rejected")
            buildError = "missing_texture name=" + badFile;
        return fail(buildError);
    }

    g.ready = true;
    Msg("LEVELSTATIC ready shaders=%u opaque=%u extra=%u unsupported=%u images=%u appended=%u",
        static_cast<uint32_t>(level.shaders.size()), g.resolver.opaqueCount, g.resolver.extraCount,
        g.resolver.unsupportedCount, static_cast<uint32_t>(g.resolver.imageCount),
        static_cast<uint32_t>(g.resolver.imageCount - g.resolver.baseImageCount));
    uint32_t logged = 0;
    for (uint32_t id = 0; id < g.resolver.entries.size() && logged < 32; ++id) {
        const level_static_material::Resolved& e = g.resolver.entries[id];
        if (e.disp != level_static_material::Disposition::Unsupported)
            continue;
        Msg("LEVELSTATIC unsupported shader=%u family=%s reason=%s", id, e.source.family.c_str(), e.reason.c_str());
        ++logged;
    }
    return true;
}

inline bool ready() { return generation().ready; }

inline level_static_material::Disposition disposition(uint32_t shaderId) {
    return generation().resolver.disposition(shaderId);
}

inline level_static_material::Status select(uint32_t shaderId, float cdistSq, float radius, float parallaxRange,
                                            bool hud, level_static_material::Quality& out) {
    return generation().resolver.select(shaderId, cdistSq, radius, parallaxRange, hud, out);
}

inline level_static_material::Status binding(uint32_t shaderId, level_static_material::Quality quality,
                                             const level_static_material::LiveParams& live,
                                             level_gloss::Binding& out) {
    return generation().resolver.binding(shaderId, quality, live, out);
}

inline level_static_material::Status material(uint32_t shaderId, level_static_material::Quality quality, float& out) {
    return generation().resolver.material(shaderId, quality, out);
}

inline bool validate(const level_static_material::LiveParams& live, std::string& error) {
    return generation().resolver.validate(live, error);
}

} // namespace vk_static_material
