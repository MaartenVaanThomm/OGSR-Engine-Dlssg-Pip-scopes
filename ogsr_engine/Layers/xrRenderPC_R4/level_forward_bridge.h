#pragma once
// Interactive draw isolation by GPT-6.3 Astra (Codex). Strict diagnostics
// below describe replay. Draw-local rejection precedes the only append.
// N7 M4 priority-one normal static forward pass producer (-level_fx, exact
// argv switch). Included from R4 translation units after stdafx.h / r4.h only;
// never from a backend header.
//
// Scope: on the exact -level_fx arm the same playback view that carries an
// active shadow and wallmark stream also carries the passive priority-one
// normal static input stream. The harvest runs immediately after the particle
// harvest, with the exact same gate and lifecycle: fx() && active(), active
// shadow and wallmark streams, collecting live view, immediate context, and a
// nonzero wallmark/shadow/lighting generation. Without the switch nothing in
// this file runs and no unarmed mode, byte, draw order or validator changes.
//
// The walk is strictly read-only. It only reads mapNormalPasses[1][0] (a
// nonempty later priority-one pass rejects the view), orders local pointer
// copies exactly like the real R4 priority-one static render - groups by
// descending ssa then ascending refOrder, group items by descending ssa via
// std::ranges::sort over a local copy - and never sorts, clears or otherwise
// mutates a live graph container. Per item it proves the live binding identity
// against the live catalog and actual visual (Type, level shader id and
// normal geometry ref), then proves the group's pass: exact vert/vert (Vertex)
// or water_regular/water_regular (Water) shader names, no real hull/domain
// stage, public UpdateDesc state proof (source-alpha / inverse-source-alpha
// ADD blend without alpha-to-coverage, depth LESS_EQUAL with no write), and
// exact pixel stages - Vert only stage 0, Water exactly stages 0..9 - with the
// stage-0 base image resolved through the shared gloss loader name map.
// Water also proves the live case-sensitive names of stages 1..5
// ($user$position, $user$accum, $user$generic_temp, $user$sky0, $user$sky1)
// and resolves stages 6..9 (normal, noise, rain, caustics) through the shared
// model image loader. Each Water draw carries those four images; any miss
// emits a stage-specific token and poisons the run. The portable
// level_forward::select then reuses
// level_wallmark::select with distance2 0 and the clamped real calcLOD render
// word, enforces the forward layout and kind/type rule and rederives every
// normal range field. Every failure emits one LEVELFORWARD error row with a
// precise token and poisons the run through level_live_bridge::fail; nothing
// throws out of the harvest.
//
// Raw lighting words come from CurrentEnv ambient/hemi_color/sun_dir XYZ
// exactly like Blender_Recorder_StandartBinding.cpp (never adapted or
// clamped); heightFog is ps_r2_ls_flags.test(R2FLAG_SSFX_HEIGHT_FOG) and the
// underground flag is ps_ssfx_is_underground != 0. skyRotation is the raw
// CurrentEnv sky_rotation (the binder_sky_color word), unadapted. The finished stream is
// checked with level_forward::validateMaterials(..., false). No
// render, graph mutation, D3D call or backend side effect occurs here.
//
// Forward producer by DeepSeek V4.1 Flash (OpenCode Go)
// Water material inputs by Claude Haiku 5.5

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <ranges>
#include <string>
#include <vector>

#include "../../Include/level_catalog.h"
#include "../../Include/level_forward.h"
#include "../../Include/level_texture.h"
#include "../../Include/level_view.h"
#include "../xrRender/FBasicVisual.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "../xrRenderDX10/dx10StateUtils.h"
#include "level_gloss_loader.h"
#include "level_live_bridge.h"
#include "level_preview_bridge.h"
#include "level_model_images.h"

// ps_r__LOD_k lives in xrRender_console.cpp, declared per-TU like the shadow
// bridge and dsgraph translation units; the formula mirrors the R4 issue path.
extern float ps_r__LOD_k;
// ps_ssfx_is_underground lives in xrRender_console.cpp (int, CMD4 integer).
extern int ps_ssfx_is_underground;

namespace level_forward_bridge
{

inline void failRow(const char* token)
{
    Msg("LEVELFORWARD error %s", token ? token : "unknown");
    level_live_bridge::fail("forward_harvest_failed");
}

inline bool passKind(const char* vs, const char* ps, level_forward::Kind& out)
{
    if (vs == nullptr || ps == nullptr)
        return false;
    // OGSR priority-one static shaders (GPT-6.3 Astra, Codex).
    if (std::strcmp(vs, "base_lplanes") == 0 && std::strcmp(ps, "base_lplanes") == 0)
    {
        out = level_forward::Kind::LightPlane;
        return true;
    }
    if (std::strcmp(vs, "dumb") == 0 && std::strcmp(ps, "dumb") == 0)
    {
        out = level_forward::Kind::SelfLight;
        return true;
    }
    if (std::strcmp(vs, "vert") == 0 && std::strcmp(ps, "vert") == 0)
    {
        out = level_forward::Kind::Vertex;
        return true;
    }
    if (std::strcmp(vs, "water_regular") == 0 && std::strcmp(ps, "water_regular") == 0)
    {
        out = level_forward::Kind::Water;
        return true;
    }
    return false;
}

inline bool liveHullOrDomain(const SPass& pass)
{
    const SHS* hs = pass.hs._get();
    const SDS* ds = pass.ds._get();
    return (hs != nullptr && hs->present) || (ds != nullptr && ds->present);
}

// Exact pixel stages: Vertex has only stage 0; Water has exactly 0..9. Each
// stage entry is present once with a non-null texture; only stage 0 is
// resolved through the gloss map (the later shader task owns the remaining
// water resource bindings).
inline bool stagesForKind(const SPass& pass, level_forward::Kind kind, const CTexture*& base)
{
    base = nullptr;
    const STextureList* textures = pass.T._get();
    if (kind == level_forward::Kind::SelfLight)
        return !textures || textures->empty();
    if (textures == nullptr)
        return false;
    if (kind == level_forward::Kind::Vertex || kind == level_forward::Kind::LightPlane)
    {
        if (textures->size() != 1u)
            return false;
        bool found = false;
        for (const auto& entry : *textures)
        {
            if (entry.first != 0u || found)
                return false;
            const CTexture* texture = entry.second._get();
            if (texture == nullptr)
                return false;
            base = texture;
            found = true;
        }
        return found && base != nullptr;
    }
    if (kind != level_forward::Kind::Water)
        return false;
    if (textures->size() != 10u)
        return false;
    uint32_t mask = 0;
    bool sawBase = false;
    for (const auto& entry : *textures)
    {
        if (entry.first >= 10u)
            return false;
        const uint32_t bit = 1u << entry.first;
        if ((mask & bit) != 0u)
            return false;
        mask |= bit;
        const CTexture* texture = entry.second._get();
        if (texture == nullptr)
            return false;
        if (entry.first == 0u)
        {
            base = texture;
            sawBase = true;
        }
    }
    return mask == 0x3FFu && sawBase && base != nullptr;
}

// Water live names: stages 1..5 must match these engine targets exactly
// (case-sensitive); stages 6..9 are the water image slots in order normal,
// noise, rain, caustics. Each failure has its own token.
inline constexpr const char* kWaterUserNames[5] = {
    "$user$position", "$user$accum", "$user$generic_temp", "$user$sky0", "$user$sky1"};
inline constexpr const char* kWaterUserTokens[5] = {
    "forward_water_stage1_name", "forward_water_stage2_name", "forward_water_stage3_name",
    "forward_water_stage4_name", "forward_water_stage5_name"};
inline constexpr const char* kWaterImageTokens[4] = {
    "forward_water_stage6_image", "forward_water_stage7_image",
    "forward_water_stage8_image", "forward_water_stage9_image"};

// Stages 1..5 by exact live name, stages 6..9 resolved to real images. Stage 0
// is left to resolveBaseImage. Fills images only on success.
inline bool resolveWaterInputs(const SPass& pass, const level_preview::DrawFailure& reject,
    std::array<std::shared_ptr<const level_model_surface::Image>, 4>& images)
{
    images = {};
    const STextureList* textures = pass.T._get();
    if (textures == nullptr)
    {
        reject("forward_water_stages_missing");
        return false;
    }
    const CTexture* stages[10]{};
    for (const auto& entry : *textures)
    {
        if (entry.first >= 10u)
        {
            reject("forward_water_stages_missing");
            return false;
        }
        stages[entry.first] = entry.second._get();
    }
    for (uint32_t stage = 1u; stage <= 5u; ++stage)
    {
        const CTexture* texture = stages[stage];
        const char* raw = texture != nullptr ? texture->cName.c_str() : nullptr;
        if (raw == nullptr || std::strcmp(raw, kWaterUserNames[stage - 1u]) != 0)
        {
            reject(kWaterUserTokens[stage - 1u]);
            return false;
        }
    }
    for (uint32_t slot = 0; slot < 4u; ++slot)
    {
        const CTexture* texture = stages[6u + slot];
        const char* raw = texture != nullptr ? texture->cName.c_str() : nullptr;
        if (raw == nullptr || raw[0] == '\0')
        {
            reject(kWaterImageTokens[slot]);
            return false;
        }
        images[slot] = level_model_images::resolve(raw);
        if (images[slot] == nullptr)
        {
            reject(kWaterImageTokens[slot]);
            return false;
        }
    }
    return true;
}

inline bool resolveBaseImage(const CTexture* texture, uint32_t& image)
{
    if (texture == nullptr)
        return false;
    const char* raw = texture->cName.c_str();
    if (raw == nullptr || raw[0] == '\0')
        return false;
    const std::string name = level_gloss_loader::normalizeName(raw);
    if (name.empty())
        return false;
    const level_gloss_loader::State& gloss = level_gloss_loader::state();
    const auto found = gloss.nameToId.find(name);
    if (found == gloss.nameToId.end())
        return false;
    image = found->second;
    return true;
}

inline void considerItem(level_forward::Stream& stream, const SPass* pass, const R_dsgraph::_NormalItem& item)
{
    if (level_live_bridge::state().failed)
        return;
    if (stream.draws.size() >= level_forward::kMaxDraws)
    {
        failRow("forward_draw_limit");
        return;
    }
    if (item.pVisual == nullptr)
    {
        failRow("forward_null_visual");
        return;
    }

    // Shared visuals binding of this view's generation, then the real catalog
    // entry and actual live visual identity (same proof as wallmarks).
    const level_live_bridge::State& live = level_live_bridge::state();
    const auto found = live.visuals.find(item.pVisual);
    if (found == live.visuals.end())
    {
        failRow("forward_visual_unmapped");
        return;
    }
    const level_live_bridge::Binding& binding = found->second;
    if (binding.generation != live.generation || live.generation == 0)
    {
        failRow("forward_generation_mismatch");
        return;
    }
    const level_preview::DrawFailure reject{"forward", failRow, pass};
    if (!binding.normal.valid)
    {
        reject("forward_normal_ref_invalid");
        return;
    }
    if (binding.type != level_forward::kTypeVertex && binding.type != level_forward::kTypeProgressive)
    {
        reject("forward_visual_type_unsupported");
        return;
    }
    if (binding.shaderId == 0)
    {
        reject("forward_shader_id_zero");
        return;
    }

    const level_catalog::Catalog& cat = level_catalog::instance();
    const level_catalog::VisualEntry* entry = cat.findVisual(binding.visual);
    if (entry == nullptr || entry->levelIndex != binding.visual)
    {
        reject("forward_visual_not_in_catalog");
        return;
    }
    if (entry->shaderId != binding.shaderId)
    {
        reject("forward_shader_id_mismatch");
        return;
    }
    if (entry->type != binding.type)
    {
        reject("forward_visual_meta_mismatch");
        return;
    }
    if (!level_view::geometryRefsMatch(entry->normal.ref, binding.normal))
    {
        reject("forward_binding_normal_mismatch");
        return;
    }
    const Fvisual* mesh = smart_cast<const Fvisual*>(item.pVisual);
    if (mesh == nullptr)
    {
        reject("forward_visual_cast_failed");
        return;
    }
    if (static_cast<uint32_t>(mesh->Type) != entry->type)
    {
        reject("forward_visual_type_mismatch");
        return;
    }
    if (mesh->getLevelShaderId() != entry->shaderId)
    {
        reject("forward_shader_id_mismatch");
        return;
    }
    if (!level_view::geometryRefsMatch(entry->normal.ref, mesh->lv_normal))
    {
        reject("forward_normal_ref_mismatch");
        return;
    }

    if (pass == nullptr)
    {
        reject("forward_null_pass");
        return;
    }
    const SVS* vs = pass->vs._get();
    const SPS* ps = pass->ps._get();
    if (vs == nullptr || vs->cName.c_str() == nullptr ||
        ps == nullptr || ps->cName.c_str() == nullptr)
    {
        reject("forward_pass_shader_missing");
        return;
    }
    level_forward::Kind kind{};
    if (!passKind(vs->cName.c_str(), ps->cName.c_str(), kind))
    {
        level_preview::unsupported(level_preview::Issue::Shader, "forward", "forward_pass_shader_pair_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }
    if (liveHullOrDomain(*pass))
    {
        level_preview::unsupported(level_preview::Issue::Shader, "forward", "forward_hull_or_domain_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }
    if (!level_forward::kindAllowsType(kind, entry->type))
    {
        const auto& materials = level_texture::instance().materials;
        const char* texture = "-";
        if (entry->shaderId < materials.size() && !materials[entry->shaderId].textures.empty() &&
            materials[entry->shaderId].textures.front() < level_texture::instance().names.size())
            texture = level_texture::instance().names[materials[entry->shaderId].textures.front()].c_str();
        Msg("LEVELFORWARDREJECT visual=%u type=%u kind=%u shader=%u vs=%s ps=%s texture=%s", binding.visual, entry->type,
            static_cast<u32>(kind), entry->shaderId, vs->cName.c_str(), ps->cName.c_str(), texture);
        reject("forward_kind_type_mismatch");
        return;
    }

    if (pass->state._get() == nullptr)
    {
        reject("forward_state_missing");
        return;
    }
    D3D_BLEND_DESC blend;
    dx10StateUtils::ResetDescription(blend);
    pass->state->state_code.UpdateDesc(blend);
    const auto& rt0 = blend.RenderTarget[0];
    const bool preserve = kind == level_forward::Kind::SelfLight;
    const bool special = preserve || kind == level_forward::Kind::LightPlane;
    const auto src = preserve ? D3D_BLEND_ZERO : D3D_BLEND_SRC_ALPHA;
    const auto dst = special ? D3D_BLEND_ONE : D3D_BLEND_INV_SRC_ALPHA;
    if (!rt0.BlendEnable || rt0.SrcBlend != src || rt0.DestBlend != dst || rt0.BlendOp != D3D_BLEND_OP_ADD ||
        (special && (rt0.SrcBlendAlpha != src || rt0.DestBlendAlpha != dst ||
            rt0.BlendOpAlpha != D3D_BLEND_OP_ADD || rt0.RenderTargetWriteMask != 15)) ||
        blend.AlphaToCoverageEnable)
    {
        level_preview::unsupported(level_preview::Issue::RenderState, "forward", "forward_blend_state_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }
    D3D_DEPTH_STENCIL_DESC depth;
    dx10StateUtils::ResetDescription(depth);
    pass->state->state_code.UpdateDesc(depth);
    if (!depth.DepthEnable || depth.DepthFunc != (preserve ? D3D_COMPARISON_ALWAYS : D3D_COMPARISON_LESS_EQUAL) ||
        depth.DepthWriteMask != D3D_DEPTH_WRITE_MASK_ZERO)
    {
        level_preview::unsupported(level_preview::Issue::RenderState, "forward", "forward_depth_state_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }

    const CTexture* base = nullptr;
    if (!stagesForKind(*pass, kind, base))
    {
        reject("forward_stages_invalid");
        return;
    }
    uint32_t image = 0;
    if (preserve)
    {
        // No live SRV. Keep the catalog material identity for range validation.
        const auto& materials = level_texture::instance().materials;
        if (entry->shaderId >= materials.size() || materials[entry->shaderId].textures.empty())
        {
            reject("forward_preserve_material");
            return;
        }
        image = materials[entry->shaderId].textures.front();
    }
    else if (!resolveBaseImage(base, image))
    {
        reject("forward_base_image_unmapped");
        return;
    }
    std::array<std::shared_ptr<const level_model_surface::Image>, 4> waterImages{};
    if (kind == level_forward::Kind::Water && !resolveWaterInputs(*pass, reject, waterImages))
        return;

    const float lod = calcLOD(item.ssa);
    const float renderLod = clampr(1.f - (1.f - lod) * ps_r__LOD_k, 0.01f, 1.f);
    if (!std::isfinite(lod) || !std::isfinite(renderLod) || renderLod < 0.01f || renderLod > 1.f)
    {
        reject("forward_render_lod_invalid");
        return;
    }

    level_forward::Draw draw{};
    if (!level_forward::select(cat, level_texture::instance(), static_cast<uint32_t>(stream.draws.size()),
            binding.visual, image, renderLod, kind, draw))
    {
        reject("forward_select_failed");
        return;
    }
    draw.waterImages = waterImages;
    stream.draws.push_back(draw);
}

inline void harvest(R_dsgraph_structure& dsgraph, level_live_bridge::SunInput& out)
{
    if (!level_lighting_bridge::fx() || !level_lighting_bridge::active())
        return;
    if (level_live_bridge::state().failed || !out.stream.active || !out.wallmarks.active)
        return;
    if (!level_live_bridge::collecting())
    {
        failRow("forward_not_collecting");
        return;
    }
    if (dsgraph.context_id != CHW::IMM_CTX_ID)
    {
        failRow("forward_non_immediate_context");
        return;
    }
    if (out.wallmarks.generation == 0 || out.wallmarks.generation != out.stream.generation)
    {
        failRow("forward_generation_mismatch");
        return;
    }
    if (!level_gloss_loader::state().ready)
    {
        failRow("forward_gloss_not_ready");
        return;
    }
    if (g_pGamePersistent == nullptr || g_pGamePersistent->Environment().CurrentEnv == nullptr)
    {
        failRow("forward_null_environment");
        return;
    }

    out.forward = level_forward::Stream{};
    out.forward.active = true;
    out.forward.generation = out.wallmarks.generation;
    const CEnvDescriptorMixer& env = *g_pGamePersistent->Environment().CurrentEnv;
    out.forward.ambient[0] = env.ambient.x;
    out.forward.ambient[1] = env.ambient.y;
    out.forward.ambient[2] = env.ambient.z;
    out.forward.hemi[0] = env.hemi_color.x;
    out.forward.hemi[1] = env.hemi_color.y;
    out.forward.hemi[2] = env.hemi_color.z;
    out.forward.sunDirection[0] = env.sun_dir.x;
    out.forward.sunDirection[1] = env.sun_dir.y;
    out.forward.sunDirection[2] = env.sun_dir.z;
    out.forward.heightFog = ps_r2_ls_flags.test(R2FLAG_SSFX_HEIGHT_FOG);
    out.forward.underground = ps_ssfx_is_underground != 0;
    out.forward.skyRotation = env.sky_rotation;

    for (uint32_t pass = 1; pass < static_cast<uint32_t>(SHADER_PASSES_MAX); ++pass)
    {
        if (!dsgraph.mapNormalPasses[1][pass].empty())
        {
            failRow("forward_later_pass_nonempty");
            return;
        }
    }

    try
    {
        const auto& map = dsgraph.mapNormalPasses[1][0];
        using Group = R_dsgraph::mapNormal_T::value_type;
        std::vector<const Group*> groups;
        groups.reserve(map.size());
        for (const auto& kv : map)
        {
            if (kv.first == nullptr || kv.second.items == nullptr)
            {
                failRow("forward_group_invalid");
                return;
            }
            if (!std::isfinite(kv.second.ssa))
            {
                failRow("forward_group_ssa_invalid");
                return;
            }
            groups.push_back(&kv);
        }
        std::ranges::sort(groups.begin(), groups.end(), [](const Group* a, const Group* b)
        {
            if (a->second.ssa > b->second.ssa)
                return true;
            if (b->second.ssa > a->second.ssa)
                return false;
            return a->second.refOrder < b->second.refOrder;
        });

        for (const Group* group : groups)
        {
            if (group->second.items->empty())
                continue;
            std::vector<const R_dsgraph::_NormalItem*> items;
            items.reserve(group->second.items->size());
            for (const auto& item : *group->second.items)
            {
                if (!std::isfinite(item.ssa))
                {
                    failRow("forward_item_ssa_invalid");
                    return;
                }
                items.push_back(&item);
            }
            std::ranges::sort(items.begin(), items.end(), [](const auto* a, const auto* b)
            {
                return a->ssa > b->ssa;
            });
            for (const R_dsgraph::_NormalItem* item : items)
            {
                considerItem(out.forward, group->first, *item);
                if (level_live_bridge::state().failed)
                    return;
            }
        }
        if (!level_live_bridge::checkEffect("forward", [&] {
                return level_forward::validateMaterials(out.forward, level_catalog::instance(),
                    level_texture::instance(), false);
            }, out.forward.draws))
        {
            failRow("forward_materials_invalid");
            return;
        }
    }
    catch (...)
    {
        failRow("forward_harvest_exception");
    }
}

} // namespace level_forward_bridge
