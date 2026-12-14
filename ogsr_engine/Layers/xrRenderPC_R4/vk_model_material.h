#pragma once
// Vulkan native N7 M1 animated model material adapter (engine side, CPU only).
//
// Thin adapter around the portable core ogsr_engine/Include/level_model_material.h:
// it reuses vk_static_material::generation().descr (with lifecycle/ready guards,
// avoiding a second Load() of all VFS descriptions), opens shaders.ltx once per
// generation, caches the level chunk 2 shader table raw strings once (never re-opens
// a file per draw), reuses vk_static_material's VfsDescription / VfsIni source
// wrappers, and feeds the actual dxRender_Visual's dbg_* shader reference (via
// getLevelShaderId / getLevelShaderName / getLevelTextureName) plus the selected
// quality and hands flag into the core, then into vk_model_harvest::buildBinding. No D3D device, SPass or GPU call anywhere: the
// real shader family/texture resolution is done from dbg_shader_id (level shader
// table index) or the replaced dbg_shader_name + dbg_texture_name pair, the shipped
// shaders.ltx and the VFS texture descriptions only. No capture-derived input, no
// hardcoded draw lists, no stale draw pointers.
//
// Per-draw API (no call sites yet):
//   init(level, params, error)     generation init at level load; caches the shader
//                                  table and opens shaders.ltx + the description manager
//   unload()                       explicit generation clear (level unload / failure)
//   ready()
//   select(visual, cdistSq, radius, parallaxRange, q)
//                                  rimp_select_sh_dynamic rule with the visual's real
//                                  IsHudVisual and squared distance
//   resolve(visual, quality, out, error)   portable lookup; generation-bound cache
//   buildBinding(visual, quality, hands, skeleton, ros, replicaRows, tessLod,
//                tessProjection, out)
//                                  resolve + vk_model_harvest::buildBinding; returns
//                                  nullptr on success, else the bounded model_* token
//
// Author: Mistral Vibe (mistral-large-4-0), 14 December 2026.
// Oracle structure: level_model_harvest.h by Muse Spark (Meta, T3 Code), alphaRef/PN
// words by GLM 5.3 Flash (Z.ai, T3 Code); Vulkan port vk_model_harvest.h by Mistral
// Vibe (mistral-large-4-0); DX12 oracle pin fcef15e26 (git show fcef15e268de8ea5c455fe10e710f12ca6a77737).
// VfsDescription / VfsIni reused from vk_static_material.h (N71StaticHook2).
// Repaired by Gemini 4 Hydrogen (Medium), 14 December 2026: qualify Quality,
// single VisualShaderRef via dbg_* getters, reuse vk_static_material::generation().descr
// with ready guards, bounded-token logging only.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../../Include/level_model_material.h"
#include "../../Include/level_reader.h"
#include "../xrRender/TextureDescrManager.h"
#include "../xrRender/FBasicVisual.h"
#include "vk_static_material.h" // VfsDescription / VfsIni reuse (N71StaticHook2)
#include "vk_model_harvest.h"    // buildBinding feed (N71ModelRef)

namespace vk_model_material {

// Console state read once at generation init (level_model_material::RuleFlags).
struct Params {
    bool detailBumpEnabled = true; // ps_r2_ls_flags.test(R2FLAG_DETAIL_BUMP)
    bool tessellation = false;    // ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION)
};

namespace detail {

inline void logError(const char* reason) {
    Msg("LEVELMODELMAT error %s", reason);
}

} // namespace detail

struct Generation {
    std::unique_ptr<CInifile> shadersLtx;      // shipped shaders.ltx, opened once per generation
    level_model_material::Resolver resolver;    // generation-bound cache
    std::vector<std::string> levelShaders;      // chunk 2 raw strings, cached once
    level_model_material::RuleFlags flags{};
    bool ready = false;
};

inline Generation& generation() {
    static Generation s_generation;
    return s_generation;
}

// Explicit generation clear: destroys shadersLtx, drops the resolver cache and
// the cached shader table. Safe to call when not ready.
inline void unload() {
    Generation& g = generation();
    g.shadersLtx.reset();
    g.resolver.clear();
    g.levelShaders.clear();
    g.ready = false;
}

// Generation init at level load. Requires vk_static_material::generation() to
// be ready (reuses its VFS CTextureDescrMngr), opens the shipped shaders.ltx
// once and caches the chunk 2 shader table; per-visual resolution stays lazy.
inline bool init(const level_reader::Level& level, const Params& params, std::string& error) {
    unload();
    const auto fail = [&](const std::string& tag) {
        error = tag;
        detail::logError(tag.c_str());
        unload();
        return false;
    };
    const auto& staticGen = vk_static_material::generation();
    if (!staticGen.ready || !staticGen.descr)
        return fail("static_descr_not_ready");
    if (level.shaders.empty())
        return fail("bad_shader_table");

    string_path shadersPath{};
    if (!FS.exist(shadersPath, fsgame::game_data, "shaders.ltx"))
        return fail("shaders_ltx_missing");

    Generation& g = generation();
    g.shadersLtx = std::make_unique<CInifile>(shadersPath); // opened once, never per draw
    g.levelShaders.reserve(level.shaders.size());
    for (const level_reader::Shader& shader : level.shaders)
        g.levelShaders.push_back(shader.raw);
    g.flags.detailBump = params.detailBumpEnabled;
    g.flags.tessellation = params.tessellation;
    g.ready = true;
    Msg("LEVELMODELMAT ready shaders=%u", static_cast<uint32_t>(g.levelShaders.size()));
    return true;
}

inline bool ready() {
    const Generation& g = generation();
    const auto& staticGen = vk_static_material::generation();
    return g.ready && g.shadersLtx != nullptr && staticGen.ready && staticGen.descr != nullptr;
}

// The dbg_* shader reference of one actual visual: shader id plus the
// OGF_TEXTURE / replaced name pair read through narrow getters.
inline level_model_material::VisualShaderRef refFromVisual(const dxRender_Visual* visual) {
    level_model_material::VisualShaderRef ref{};
    if (visual != nullptr) {
        ref.shaderId = visual->getLevelShaderId();
        const char* s = visual->getLevelShaderName();
        const char* t = visual->getLevelTextureName();
        ref.shaderName = s != nullptr ? s : "";
        ref.textureList = t != nullptr ? t : "";
    }
    return ref;
}

// HQ/LQ observation-time selection: the rimp_select_sh_dynamic PHASE_NORMAL rule
// with the visual's real HUD flag and the real squared distance passed through
// before any early return. Fails closed on non-finite input.
inline bool select(const dxRender_Visual* visual, float cdistSq, float radius, float parallaxRange,
                   level_model_material::Quality& out) {
    const bool hud = visual != nullptr && visual->IsHudVisual;
    return level_model_material::selectQualityChecked(cdistSq, radius, parallaxRange, hud, out);
}

// Portable lookup for one actual visual at one quality. The generation cache makes
// repeated draws of the same visual O(1) with no re-read of ini/descriptions and no
// file re-open. live carries the console values of the accepted draw
// (ps_r2_df_parallax_h, ps_r_alphatest_threshold).
inline bool resolve(const level_model_material::VisualShaderRef& ref,
                    level_model_material::Quality quality, bool hands,
                    const level_model_material::LiveParams& live,
                    level_model_material::Resolved& out, std::string& error) {
    Generation& g = generation();
    if (!g.ready || !g.shadersLtx) {
        error = "model_generation_not_ready";
        return false;
    }
    const auto& staticGen = vk_static_material::generation();
    if (!staticGen.ready || !staticGen.descr) {
        error = "static_descr_not_ready";
        return false;
    }
    level_model_material::ShaderEntry entry;
    if (!level_model_material::shaderEntryFromVisual(ref, g.levelShaders, entry, error)) {
        detail::logError(error.c_str());
        return false;
    }
    vk_static_material::detail::VfsIni vfsIni(*g.shadersLtx);
    vk_static_material::detail::VfsDescription description(*staticGen.descr);
    if (!g.resolver.resolve(entry, quality, hands, g.flags, live, description, vfsIni, out, error)) {
        detail::logError(error.c_str());
        return false;
    }
    return true;
}

inline bool resolve(const dxRender_Visual* visual, level_model_material::Quality quality, bool hands,
                    const level_model_material::LiveParams& live,
                    level_model_material::Resolved& out, std::string& error) {
    if (visual == nullptr) {
        error = "model_visual_null";
        detail::logError(error.c_str());
        return false;
    }
    return resolve(refFromVisual(visual), quality, hands, live, out, error);
}

// Feeds the resolved inputs into vk_model_harvest::buildBinding. Returns nullptr on
// success; any other return is a stable bounded model_* token (already logged by the
// harvest), or the lookup's fail-closed token when the material itself is
// unsupported. Single render thread; the token buffer is thread_local.
inline const char* buildBinding(const dxRender_Visual* visual, level_model_material::Quality quality,
    bool hands, const level_model_material::LiveParams& live, CSkeletonX* skeleton, CROS_impl* ros,
    uint32_t replicaRows, float tessLod, const float* tessProjection,
    level_model_surface::Binding& out) {
    static thread_local std::string token;
    level_model_material::Resolved resolved;
    std::string error;
    if (!resolve(visual, quality, hands, live, resolved, error)) {
        token = error;
        return token.c_str();
    }
    const uint32_t stages = static_cast<uint32_t>(resolved.stageNames.size());
    const char* names[6] = {};
    for (uint32_t s = 0; s < stages && s < 6u; ++s)
        names[s] = resolved.stageNames[s].c_str();
    return vk_model_harvest::buildBinding(resolved.mode, names, stages, resolved.material,
        resolved.scale, resolved.parallax, resolved.alphaRef, skeleton, ros, hands,
        replicaRows, tessLod, tessProjection, out);
}

} // namespace vk_model_material
