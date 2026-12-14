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
// flora weights, validates and returns the binding. It never logs and never
// touches state: every problem fails closed with false. No pointer is ever
// used as identity; the map is keyed by normalized texture name only.
// Static gloss load side by Muse Spark (Meta MSL, T3 Code).

#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>

#include "../../Include/level_gloss.h"
#include "../../Include/level_texture.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/xrRender_console.h"

namespace level_gloss_loader {

struct State {
    bool ready = false;
    std::unordered_map<std::string, uint32_t> nameToId;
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
    if (mode == level_gloss::Mode::Foliage) {
        binding.dry = ps_ssfx_florafixes_1.z;
        binding.wet = ps_ssfx_florafixes_1.w;
    }
    if (!level_gloss::validate(binding, cat.names.size()))
        return ResolveError::Binding;
    out = binding;
    return ResolveError::None;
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
            level_gloss::Mode mode{};
            if (!level_gloss::classify(pass->ps->cName.c_str(), mode))
                continue;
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
    level_gloss::Mode mode{};
    if (!level_gloss::classify(pass->ps->cName.c_str(), mode))
        return false;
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
    if (!level_gloss::validateSurface(binding, level_texture::instance().names.size()))
        return false;
    out = binding;
    return true;
}

} // namespace level_gloss_loader
