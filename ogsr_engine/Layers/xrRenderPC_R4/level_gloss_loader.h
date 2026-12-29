#pragma once
// N7 M1 static gloss load side (L), R4 side. Included from R4 translation
// units after stdafx.h / r4.h (r4_loader.cpp, level_texture_loader.h); it
// includes only engine value headers plus the std-only level_gloss.h, so it
// introduces no static-init dependence and no circular includes.
//
// load() walks the real CRender::Shaders table handed in explicitly from
// r4_loader.cpp: every shader id in order, E[0] (HQ) then E[1] (LQ), pass 0
// only when the element's iPriority/2 == 0 (the real deferred value 1).
// Unused nulls (shader, element, pass, PS) and unrecognized PS names are
// skipped, never fatal. For each recognized PS the required stage texture
// names are appended to the level_texture catalog in slot order, deduped
// against every existing catalog name, so the normal LEVELTEX loop decodes
// and uploads them; scale comes from the real stage-0 m_detail_scale and
// dry/wet from the real ps_ssfx_florafixes_1.z/.w (Foliage only). Any failed
// lookup for needed input (missing, duplicate or null required stage
// including stage 0, bad scale, failed validation) emits one LEVELTEX error
// and fails the load through the normal loader poison, with state cleared.
// Success logs nothing.
//
// bind() resolves one live SPass for an accepted real group (called by D):
// it classifies the actual PS, resolves the required stages through the
// load-time name map (no per-draw linear scan), re-reads stage 0 and the
// flora weights, resolves the parallax words (height stage 2 plus the live
// console values, profile-gated) and validates everything through
// validateParallax. It never logs and never touches state: every problem
// fails closed with false. No pointer is ever used as identity; the map is
// keyed by normalized texture name only.
// N7 M1 D static detail: load() runs a second scan over the same inventory
// in the same order (same classifications, priority-0 HQ/LQ E[0]/E[1]
// pass 0): DetailBump appends pixel stages 3 and 5 in that order, detail
// Flat (level_gloss::flatDetail) appends pixel stage 1, all other passes
// append nothing, with the same dedup, stage safety and poison as the first
// scan. bind() resolves the detail ids from the actual pass through the
// load-time map (DetailBump: stage 3 -> detailImage, stage 5 ->
// detailCorrection; detail Flat: stage 1 -> detailImage plus the real
// stage-0 m_detail_scale -> flatDetailScale), never appending, and gates on
// level_gloss::validateDetail.
// N7 M1 static parallax (D): load() runs a third scan over the same
// inventory in the same order with the same validated classifications: only
// passes with level_gloss::parallaxFor(ps) != None append pixel stage 2
// (the height map), with the same dedup, stage safety and poison; every
// other pass appends nothing and performs no additional lookup. bind() resolves
// the height id from the actual pass through the load-time map, never
// appending: Classic takes the real ps_r2_df_parallax_h, Steep the real
// ps_ssfx_pom xyzw and only under the pinned profile (R2FLAG_STEEP_PARALLAX
// active, no refine pass), and every bind is gated on
// level_gloss::validateParallax. No D3D calls anywhere in this file.
// N7 M2 sun wind (D): load() runs a fourth scan over the same inventory in
// the same order, but only on the exact -level_sun mode: for branch-case
// shadow passes only (E[SE_R2_SHADOW] pass 0 whose VS is
// shadow_direct_tree_aref) it requires exactly one vertex-stage waves
// texture and appends its one unique new name through the shared dedup
// core, so a sun profile grows by exactly one image at the end. Non-sun
// profiles append nothing. The harvest reads the appended id back by name
// for its per-batch wind agreement check.
// Static gloss load side by Muse Spark (Meta MSL, T3 Code); static detail by
// Muse Spark (Meta MSL, T3 Code); static parallax by Muse Spark (Meta MSL,
// T3 Code); sun wind by Muse Spark (Meta MSL, T3 Code).

#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>

#include "../../Include/level_forward.h"
#include "../../Include/level_gloss.h"
#include "../../Include/level_texture.h"
#include "../../Include/level_wind_scan.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/xrRender_console.h"
#include "level_lighting_bridge.h"
#include "level_interactive.h"
#include "../xrRender/r5_options.h"
#include "r2_types.h"

namespace level_gloss_loader {

// Branch-case shadow vertex shader: the only SE_R2_SHADOW VS that samples
// the wind waves texture with alpha test. Lowercase, matching the compiled
// pass names (CBlender_Compile lowercases every VS name).
inline constexpr char kSunWindBranchVs[] = "shadow_direct_tree_aref";

struct State {
    bool ready = false;
    std::unordered_map<std::string, uint32_t> nameToId;
    // N7 M2 sun wind (D): catalog id of the one waves image the sun wind
    // scan appended; meaningful only when windArmed. Cleared with the rest
    // of the state on every load start and on any load failure, exactly
    // like the existing map.
    bool windArmed = false;
    // The sun wind scan found no branch wind shader: the level needs no waves
    // image. Never set together with windArmed; a bad or ambiguous branch
    // shader still fails the load.
    bool windNone = false;
    uint32_t windImage = level_gloss::unused;
    // Terrain puddles: the three level-independent textures of CBlender_BmmD.
    uint32_t puddlePerlin = level_gloss::unused;
    uint32_t puddleNormal = level_gloss::unused;
    uint32_t puddleSplash = level_gloss::unused;
};

inline State& state() {
    static State s;
    return s;
}

inline void unload() {
    state() = State{};
}

// ASCII case fold with backslashes kept; a trailing ".dds" never survives,
// mirroring level_texture_loader::normalizeTextureName so both sides agree
// on the catalog spelling.
inline std::string normalizeName(const char* text) {
    std::string name;
    if (text != nullptr)
        name.assign(text);
    for (char& c : name)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".dds") == 0)
        name.resize(name.size() - 4);
    return name;
}

namespace detail {

enum class StageError { None, Missing, Duplicate, Null, BadName };

// Exactly one non-null texture must sit at the pixel stage: anything else is
// ambiguous input and fails closed. A null T list reads as missing.
inline StageError findStage(const SPass* pass, uint32_t stage, const CTexture*& out) {
    out = nullptr;
    if (pass == nullptr || !pass->T._get())
        return StageError::Missing;
    uint32_t hits = 0;
    for (const auto& entry : *pass->T) {
        if (entry.first != stage)
            continue;
        ++hits;
        if (hits > 1)
            return StageError::Duplicate;
        const CTexture* tex = entry.second._get();
        if (tex == nullptr)
            return StageError::Null;
        out = tex;
    }
    return hits == 1 ? StageError::None : StageError::Missing;
}

enum class ResolveError { None, Stage, Base, Scale, Binding };

// Resolves one recognized pass into a binding. With appendNew, names absent
// from the catalog are appended (load path); otherwise they must already be
// mapped (bind path). failStage carries the offending pixel stage for Stage
// and Base errors. Reads only: no texture decode, no upload, no state change
// beyond the catalog append.
inline ResolveError resolve(const SPass* pass, level_gloss::Mode mode, const uint32_t (&req)[4],
    bool appendNew, uint32_t& failStage, level_gloss::Binding& out) {
    level_gloss::Binding binding{};
    binding.mode = mode;
    auto& cat = level_texture::instance();
    State& s = state();

    for (uint32_t slot = 0; slot < 4; ++slot) {
        if (req[slot] == level_gloss::unused) {
            binding.images[slot] = level_gloss::unused;
            continue;
        }
        const CTexture* tex = nullptr;
        if (findStage(pass, req[slot], tex) != StageError::None) {
            failStage = req[slot];
            return ResolveError::Stage;
        }
        const char* raw = tex->cName.c_str();
        if (raw == nullptr || raw[0] == '\0') {
            failStage = req[slot];
            return ResolveError::Stage;
        }
        const std::string name = normalizeName(raw);
        if (name.empty()) {
            failStage = req[slot];
            return ResolveError::Stage;
        }
        const auto found = s.nameToId.find(name);
        if (found != s.nameToId.end()) {
            binding.images[slot] = found->second;
        } else if (appendNew) {
            const uint32_t id = static_cast<uint32_t>(cat.names.size());
            cat.names.push_back(name);
            s.nameToId.emplace(name, id);
            binding.images[slot] = id;
        } else {
            failStage = req[slot];
            return ResolveError::Stage;
        }
    }

    const CTexture* base = nullptr;
    if (findStage(pass, 0, base) != StageError::None) {
        failStage = 0;
        return ResolveError::Base;
    }
    if (mode == level_gloss::Mode::Detail || mode == level_gloss::Mode::DetailBump ||
        mode == level_gloss::Mode::Terrain) {
        binding.scale = base->m_detail_scale;
        if (!(binding.scale > 0.f) || !std::isfinite(binding.scale))
            return ResolveError::Scale;
    }
    // CBlender_BmmD names the mask after the base texture. A missing file takes
    // the texture loader's placeholder, as in R4. Native only: hybrid has no
    // puddles and refuses missing files.
    if (mode == level_gloss::Mode::Terrain && level_interactive::nativeOnly()) {
        const char* raw = base->cName.c_str();
        const std::string baseName = normalizeName(raw);
        if (baseName.empty()) {
            failStage = 0;
            return ResolveError::Base;
        }
        const std::string mask = baseName + "_puddles_mask";
        const auto found = s.nameToId.find(mask);
        if (found != s.nameToId.end()) {
            binding.puddleMask = found->second;
        } else if (appendNew) {
            binding.puddleMask = static_cast<uint32_t>(cat.names.size());
            cat.names.push_back(mask);
            s.nameToId.emplace(mask, binding.puddleMask);
        } else {
            failStage = 0;
            return ResolveError::Base;
        }
    }
    if (mode == level_gloss::Mode::Foliage) {
        binding.dry = ps_ssfx_florafixes_1.z;
        binding.wet = ps_ssfx_florafixes_1.w;
    }
    if (!level_gloss::validate(binding, cat.names.size()))
        return ResolveError::Binding;
    out = binding;
    return ResolveError::None;
}

// Resolves one normalized texture name to a catalog id: with appendNew an
// absent name is appended at the end of the profile, otherwise it must
// already be mapped. The shared dedup core behind every load-time append.
inline bool appendImageName(const std::string& name, bool appendNew, uint32_t& idOut) {
    if (name.empty())
        return false;
    auto& cat = level_texture::instance();
    State& s = state();
    const auto found = s.nameToId.find(name);
    if (found != s.nameToId.end()) {
        idOut = found->second;
        return true;
    }
    if (!appendNew)
        return false;
    const uint32_t id = static_cast<uint32_t>(cat.names.size());
    cat.names.push_back(name);
    s.nameToId.emplace(name, id);
    idOut = id;
    return true;
}

// Looks up one pixel stage's texture name and resolves it to a catalog id:
// with appendNew an absent name is appended, otherwise it must already be
// mapped. Missing, duplicate or null stage, empty name and (without append)
// unmapped name all fail with failStage set to the offending stage.
inline bool appendStageImage(const SPass* pass, uint32_t stage, bool appendNew, uint32_t& failStage,
    uint32_t& idOut) {
    const CTexture* tex = nullptr;
    if (findStage(pass, stage, tex) != StageError::None) {
        failStage = stage;
        return false;
    }
    const char* raw = tex->cName.c_str();
    if (raw == nullptr || raw[0] == '\0') {
        failStage = stage;
        return false;
    }
    const std::string name = normalizeName(raw);
    if (name.empty()) {
        failStage = stage;
        return false;
    }
    if (!appendImageName(name, appendNew, idOut)) {
        failStage = stage;
        return false;
    }
    return true;
}

} // namespace detail

// Collects every recognized deferred pass0's gloss inputs into the texture
// catalog. Returns false after one LEVELTEX error with state cleared.
inline bool load(const xr_vector<ref_shader>& shaders) {
    State& s = state();
    s = State{};
    auto& cat = level_texture::instance();
    s.nameToId.reserve(cat.names.size() * 2 + 8);
    for (uint32_t id = 0; id < cat.names.size(); ++id)
        s.nameToId.emplace(cat.names[id], id);

    // Water's base image is the one its script binds, which the level's shader
    // list need not name.
    if (level_interactive::nativeOnly()) {
        for (uint32_t shaderId = 0; shaderId < shaders.size(); ++shaderId) {
            const Shader* shader = shaders[shaderId]._get();
            if (!shader)
                continue;
            for (uint32_t e = 0; e < 2; ++e) {
                const ShaderElement* element = shader->E[e]._get();
                if (!element || element->passes.empty() || !element->passes[0]._get())
                    continue;
                const SPass* pass = element->passes[0]._get();
                if (!pass->vs._get() || !pass->ps._get() ||
                    !level_forward::baseFromPass(pass->vs->cName.c_str(), pass->ps->cName.c_str()))
                    continue;
                uint32_t failStage = 0;
                uint32_t id = level_gloss::unused;
                // A pass with no usable stage 0 is refused where it is drawn.
                if (detail::appendStageImage(pass, 0, true, failStage, id))
                    Msg("LEVELTEX water base shader=%u image=%u", shaderId, id);
            }
        }
    }

    for (uint32_t shaderId = 0; shaderId < shaders.size(); ++shaderId) {
        const ref_shader& holder = shaders[shaderId];
        if (!holder._get())
            continue;
        const Shader* shader = holder._get();
        for (uint32_t e = 0; e < 2; ++e) {
            const ref_selement& element = shader->E[e];
            if (!element._get())
                continue;
            if (element->flags.iPriority / 2u != 0u)
                continue;
            if (element->passes.empty())
                continue;
            const ref_pass& passHolder = element->passes[0];
            if (!passHolder._get())
                continue;
            const SPass* pass = passHolder._get();
            if (!pass->ps._get() || pass->ps->cName.c_str() == nullptr)
                continue;
            const auto* variant = level_gloss::findVariant(pass->ps->cName.c_str(), level_interactive::terrainHigh());
            if (!variant)
                continue;
            const auto mode = variant->mode;
            uint32_t req[4]{level_gloss::unused, level_gloss::unused, level_gloss::unused,
                level_gloss::unused};
            if (!level_gloss::stages(mode, req)) {
                s = State{};
                Msg("LEVELTEX error gloss_bad_mode shader=%u", shaderId);
                return false;
            }
            level_gloss::Binding binding{};
            uint32_t failStage = 0;
            const detail::ResolveError error = detail::resolve(pass, mode, req, true, failStage, binding);
            if (error != detail::ResolveError::None) {
                s = State{};
                switch (error) {
                case detail::ResolveError::Stage:
                    Msg("LEVELTEX error gloss_bad_stage shader=%u stage=%u", shaderId, failStage);
                    break;
                case detail::ResolveError::Base:
                    Msg("LEVELTEX error gloss_bad_base shader=%u", shaderId);
                    break;
                case detail::ResolveError::Scale:
                    Msg("LEVELTEX error gloss_bad_scale shader=%u", shaderId);
                    break;
                default:
                    Msg("LEVELTEX error gloss_invalid_binding shader=%u", shaderId);
                    break;
                }
                return false;
            }
        }
    }
    // N7 M1 D second scan: same inventory, same order, same pass filter and
    // same classifications. DetailBump appends pixel stages 3 and 5 in that
    // order, detail Flat appends pixel stage 1, every other pass appends
    // nothing. Same dedup (shared nameToId/catalog), same stage safety and
    // same poison: the first failure clears the state and fails the load.
    for (uint32_t shaderId = 0; shaderId < shaders.size(); ++shaderId) {
        const ref_shader& holder = shaders[shaderId];
        if (!holder._get())
            continue;
        const Shader* shader = holder._get();
        for (uint32_t e = 0; e < 2; ++e) {
            const ref_selement& element = shader->E[e];
            if (!element._get())
                continue;
            if (element->flags.iPriority / 2u != 0u)
                continue;
            if (element->passes.empty())
                continue;
            const ref_pass& passHolder = element->passes[0];
            if (!passHolder._get())
                continue;
            const SPass* pass = passHolder._get();
            if (!pass->ps._get() || pass->ps->cName.c_str() == nullptr)
                continue;
            const auto* variant = level_gloss::findVariant(pass->ps->cName.c_str(), level_interactive::terrainHigh());
            if (!variant)
                continue;
            const auto mode = variant->mode;
            uint32_t extra[2]{level_gloss::unused, level_gloss::unused};
            uint32_t extraCount = 0;
            if (mode == level_gloss::Mode::DetailBump) {
                extra[0] = 3;
                extra[1] = 5;
                extraCount = 2;
            } else if (variant->flatDetail) {
                extra[0] = 1;
                extraCount = 1;
            } else {
                continue;
            }
            for (uint32_t k = 0; k < extraCount; ++k) {
                uint32_t id = level_gloss::unused;
                uint32_t failStage = 0;
                if (!detail::appendStageImage(pass, extra[k], true, failStage, id)) {
                    s = State{};
                    Msg("LEVELTEX error gloss_bad_stage shader=%u stage=%u", shaderId, failStage);
                    return false;
                }
            }
        }
    }
    // N7 M1 static parallax third scan: same inventory, same order, same
    // pass filter and same validated classifications. Only passes with a
    // non-None parallax class append pixel stage 2 (the height map), with
    // the same dedup, stage safety and poison as the scans above; every
    // other pass appends nothing and performs no additional lookup.
    for (uint32_t shaderId = 0; shaderId < shaders.size(); ++shaderId) {
        const ref_shader& holder = shaders[shaderId];
        if (!holder._get())
            continue;
        const Shader* shader = holder._get();
        for (uint32_t e = 0; e < 2; ++e) {
            const ref_selement& element = shader->E[e];
            if (!element._get())
                continue;
            if (element->flags.iPriority / 2u != 0u)
                continue;
            if (element->passes.empty())
                continue;
            const ref_pass& passHolder = element->passes[0];
            if (!passHolder._get())
                continue;
            const SPass* pass = passHolder._get();
            if (!pass->ps._get() || pass->ps->cName.c_str() == nullptr)
                continue;
            const auto* variant = level_gloss::findVariant(pass->ps->cName.c_str(), level_interactive::terrainHigh());
            if (!variant)
                continue;
            if (variant->parallax == level_gloss::Parallax::None)
                continue;
            uint32_t id = level_gloss::unused;
            uint32_t failStage = 0;
            if (!detail::appendStageImage(pass, 2, true, failStage, id)) {
                s = State{};
                Msg("LEVELTEX error gloss_bad_stage shader=%u stage=%u", shaderId, failStage);
                return false;
            }
        }
    }
    // N7 M2 sun wind fourth scan (D): only on the exact -level_sun mode, so
    // every other profile appends nothing here. Same inventory, same order:
    // for branch-case shadow passes only (E[SE_R2_SHADOW] pass 0 whose VS is
    // the branch wind VS), require exactly one live waves texture at the
    // vertex stage (the SH_Texture vertex range at the CTexture::rstVertex
    // slot, never a guessed pixel slot) and collect its normalized name.
    // Exactly one unique name across the whole scan is required and it must
    // be new to the catalog: it is appended once through the shared dedup
    // helper, so a sun profile grows by exactly one image at the end with no
    // reorder. Anything else (no branch case, missing or ambiguous vertex
    // stage, null texture, empty name, a second distinct name, an
    // already-known name) clears the state and fails the load with one
    // LEVELTEX error, exactly like the scans above.
    if (level_lighting_bridge::sun()) {
        static_assert(SE_R2_SHADOW < 6, "sun wind scan reads the real shadow element");
        level_wind_scan::Scan wind;
        for (uint32_t shaderId = 0; shaderId < shaders.size(); ++shaderId) {
            const ref_shader& holder = shaders[shaderId];
            if (!holder._get())
                continue;
            const Shader* shader = holder._get();
            const ref_selement& element = shader->E[SE_R2_SHADOW];
            if (!element._get())
                continue;
            if (element->passes.empty())
                continue;
            const ref_pass& passHolder = element->passes[0];
            if (!passHolder._get())
                continue;
            const SPass* pass = passHolder._get();
            if (!pass->vs._get() || pass->vs->cName.c_str() == nullptr)
                continue;
            if (std::strcmp(pass->vs->cName.c_str(), kSunWindBranchVs) != 0)
                continue;
            const STextureList* list = pass->T._get();
            if (list == nullptr) {
                s = State{};
                Msg("LEVELTEX error gloss_bad_wind_stage shader=%u stage=%u", shaderId,
                    static_cast<uint32_t>(CTexture::rstVertex));
                return false;
            }
            const CTexture* wave = nullptr;
            uint32_t vertexHits = 0;
            for (const auto& entry : *list) {
                if (entry.first < static_cast<uint32_t>(CTexture::rstVertex) ||
                    entry.first >= static_cast<uint32_t>(CTexture::rstGeometry))
                    continue;
                ++vertexHits;
                if (vertexHits > 1 || entry.first != static_cast<uint32_t>(CTexture::rstVertex)) {
                    s = State{};
                    Msg("LEVELTEX error gloss_bad_wind_stage shader=%u stage=%u", shaderId, entry.first);
                    return false;
                }
                const CTexture* tex = entry.second._get();
                if (tex == nullptr) {
                    s = State{};
                    Msg("LEVELTEX error gloss_bad_wind_stage shader=%u stage=%u", shaderId, entry.first);
                    return false;
                }
                wave = tex;
            }
            if (wave == nullptr) {
                s = State{};
                Msg("LEVELTEX error gloss_bad_wind_stage shader=%u stage=%u", shaderId,
                    static_cast<uint32_t>(CTexture::rstVertex));
                return false;
            }
            const char* raw = wave->cName.c_str();
            if (raw == nullptr || raw[0] == '\0') {
                s = State{};
                Msg("LEVELTEX error gloss_bad_wind shader=%u", shaderId);
                return false;
            }
            const std::string name = normalizeName(raw);
            if (name.empty()) {
                s = State{};
                Msg("LEVELTEX error gloss_bad_wind shader=%u", shaderId);
                return false;
            }
            if (!wind.add(name)) {
                s = State{};
                Msg("LEVELTEX error gloss_wind_ambiguous shader=%u", shaderId);
                return false;
            }
        }
        if (wind.none() && !level_interactive::nativeOnly()) {
            s = State{};
            Msg("LEVELTEX error gloss_no_wind");
            return false;
        }
        if (wind.none()) {
            wind.addGrass(!!FS.exist(fsgame::level, fsgame::level_files::level_details));
            if (!wind.none())
                Msg("LEVELTEX wind grass reason=no_branch_shader");
        }
        if (wind.none()) {
            s.windNone = true;
            Msg("LEVELTEX wind none reason=no_branch_shader");
        } else {
        if (s.nameToId.find(wind.name) != s.nameToId.end()) {
            s = State{};
            Msg("LEVELTEX error gloss_wind_known");
            return false;
        }
        // The name is new by the check above, so this appends exactly one
        // image at the end of the profile in first-appearance order. The
        // catalog id comes from the name map, never from a hardcoded index
        // or asset name.
        uint32_t windId = level_gloss::unused;
        if (!detail::appendImageName(wind.name, true, windId) || windId == level_gloss::unused) {
            s = State{};
            Msg("LEVELTEX error gloss_bad_wind");
            return false;
        }
        s.windImage = windId;
        s.windArmed = true;
        }
    }
    if (!detail::appendImageName("fx\\puddles_perlin", true, s.puddlePerlin) ||
        !detail::appendImageName("fx\\water_normal", true, s.puddleNormal) ||
        !detail::appendImageName("fx\\water_sbumpvolume", true, s.puddleSplash)) {
        s = State{};
        Msg("LEVELTEX error gloss_bad_puddles");
        return false;
    }
    s.ready = true;
    return true;
}

// Binds one live pass of an accepted real group. Silent and side-effect
// free; false on anything unexpected (no state, null pass, unknown PS,
// ambiguous or missing stage including stage 0, unmapped image, failed
// validation). On Foliage the surface normal is additionally resolved here at
// bind time only: pixel stage 1 of the same pass through findStage,
// normalizeName and the completed load's nameToId map (missing, null,
// duplicate or unmapped fails closed, never appended); the catalog order is
// untouched because the normal images already arrived via other passes. Every
// mode must then pass level_gloss::validateSurface.
inline bool bind(SPass* pass, level_gloss::Binding& out) {
    // The texture catalog must have completed the same load: a poisoned
    // decode/upload path clears the gloss map through the loader, and this
    // second gate keeps a stale ready flag unusable even if clearing were
    // ever skipped.
    if (pass == nullptr || !state().ready || !level_texture::instance().ready)
        return false;
    if (!pass->ps._get() || pass->ps->cName.c_str() == nullptr)
        return false;
    // Resolve the three static material decisions once per live group.
    const auto* variant = level_gloss::findVariant(pass->ps->cName.c_str(), level_interactive::terrainHigh());
    if (!variant)
        return false;
    const auto mode = variant->mode;
    uint32_t req[4]{level_gloss::unused, level_gloss::unused, level_gloss::unused,
        level_gloss::unused};
    if (!level_gloss::stages(mode, req))
        return false;
    uint32_t failStage = 0;
    level_gloss::Binding binding{};
    if (detail::resolve(pass, mode, req, false, failStage, binding) != detail::ResolveError::None)
        return false;
    if (mode == level_gloss::Mode::Foliage) {
        const CTexture* normal = nullptr;
        if (detail::findStage(pass, 1, normal) != detail::StageError::None)
            return false;
        const char* raw = normal->cName.c_str();
        if (raw == nullptr || raw[0] == '\0')
            return false;
        const std::string name = normalizeName(raw);
        if (name.empty())
            return false;
        const auto found = state().nameToId.find(name);
        if (found == state().nameToId.end())
            return false;
        binding.foliageNormal = found->second;
    }
    // N7 M1 D: strict live pass lookup for the detail ids, never appended.
    // DetailBump takes stage 3 -> detailImage and stage 5 ->
    // detailCorrection; detail Flat takes stage 1 -> detailImage plus the
    // real stage-0 m_detail_scale -> flatDetailScale. Any lookup failure
    // fails closed; there is no fallback to the unused sentinel.
    if (mode == level_gloss::Mode::DetailBump) {
        uint32_t id = level_gloss::unused;
        uint32_t failStage = 0;
        if (!detail::appendStageImage(pass, 3, false, failStage, id))
            return false;
        binding.detailImage = id;
        if (!detail::appendStageImage(pass, 5, false, failStage, id))
            return false;
        binding.detailCorrection = id;
    } else if (variant->flatDetail) {
        if (mode != level_gloss::Mode::Flat)
            return false;
        uint32_t id = level_gloss::unused;
        uint32_t failStage = 0;
        if (!detail::appendStageImage(pass, 1, false, failStage, id))
            return false;
        binding.detailImage = id;
        const CTexture* base = nullptr;
        if (detail::findStage(pass, 0, base) != detail::StageError::None)
            return false;
        binding.flatDetailScale = base->m_detail_scale;
    }
    // N7 M1 static parallax: no texture lookup on disabled paths. None keeps
    // the default words (unused height, zero height/AO) untouched; Classic
    // and Steep resolve the pixel-stage-2 height id through the load-time
    // map, never appending. Classic takes the real ps_r2_df_parallax_h;
    // OGSR Minimum by GPT-6.3 Astra (Codex). With ALLOW_STEEPPARALLAX
    // disabled, sload.h takes the classic branch even for USE_STEEPPARALLAX.
    // Reference captures still require the pinned shader options below.
    binding.parallax = variant->parallax;
    if (binding.parallax == level_gloss::Parallax::Steep && level_interactive::enabled() &&
        !ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX))
        binding.parallax = level_gloss::Parallax::Classic;
    if (binding.parallax != level_gloss::Parallax::None) {
        uint32_t heightId = level_gloss::unused;
        uint32_t heightStage = 0;
        if (!detail::appendStageImage(pass, 2, false, heightStage, heightId))
            return false;
        binding.heightImage = heightId;
        if (binding.parallax == level_gloss::Parallax::Classic) {
            binding.parallaxHeight = ps_r2_df_parallax_h;
        } else {
            if (!ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX) || r5_options::pick<BOOL>(ps_ssfx_pom_refine, FALSE))
                return false;
            binding.pom[0] = ps_ssfx_pom.x;
            binding.pom[1] = ps_ssfx_pom.y;
            binding.pom[2] = ps_ssfx_pom.z;
            binding.pom[3] = ps_ssfx_pom.w;
        }
    }
    // Every bind, including Parallax::None, is gated on validateParallax,
    // which chains validateDetail (and through it validateSurface and
    // validate) with the parallax word contract on top.
    if (!level_gloss::validateParallax(binding, level_texture::instance().names.size()))
        return false;
    out = binding;
    return true;
}

} // namespace level_gloss_loader
