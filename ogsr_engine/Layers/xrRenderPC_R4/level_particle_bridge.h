#pragma once
// N7 M4 particle producer. Runs immediately after the wallmark harvest at
// the exact -level_fx gate. It passively observes the three live forward
// graphs and expands accepted sprite particles into CPU vertices only.
// Particle producer by MAI Code 2 (GitHub Copilot, T3 Code).
// OGSR optional distortion handling by GPT-6.3 Astra (Codex).

#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "../../xr_3da/xr_object.h" // section name of a skipped distortion object
#include "../../Include/level_particles.h"
#include "../xrRender/FVF.h"
#include "../xrRender/ParticleEffect.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "../xrRenderDX10/dx10StateUtils.h"
#include "level_live_bridge.h"
#include "level_preview_bridge.h"
#include "level_model_images.h"

void ParticleRenderStream(PS::CParticleEffect& effect, PAPI::Particle* particles,
    FVF::LIT* vertices, u32 from, u32 to);

namespace level_particle_bridge
{

inline constexpr uint32_t kMaxDraws = 4096u;
inline constexpr uint32_t kMaxQuadsPerDraw = 16384u;
inline constexpr uint32_t kMaxQuadsTotal = 65536u;
inline constexpr uint32_t kMaxOrdinals = 65536u;

static_assert(sizeof(FVF::LIT) == 24, "particle source vertex must be 24 bytes");
static_assert(offsetof(FVF::LIT, p) == 0, "particle source position offset");
static_assert(offsetof(FVF::LIT, color) == 12, "particle source color offset");
static_assert(offsetof(FVF::LIT, t) == 16, "particle source uv offset");
static_assert(sizeof(FVF::LIT) == sizeof(level_particles::Vertex), "particle vertex layouts differ");

inline void failRow(const char* token)
{
    Msg("LEVELPART error %s", token ? token : "unknown");
    level_live_bridge::fail("particle_harvest_failed");
}

inline bool passName(const auto* shader, const char* expected)
{
    return shader != nullptr && shader->cName.c_str() != nullptr &&
        std::strcmp(shader->cName.c_str(), expected) == 0;
}

inline bool liveHullOrDomain(const SPass& pass)
{
    const SHS* hs = pass.hs._get();
    const SDS* ds = pass.ds._get();
    return (hs != nullptr && hs->present) || (ds != nullptr && ds->present);
}

inline bool exactStages(
    const SPass& pass, bool position, const CTexture*& base)
{
    base = nullptr;
    const STextureList* textures = pass.T._get();
    if (textures == nullptr || textures->size() != (position ? 2u : 1u))
        return false;
    bool foundBase = false;
    bool foundPosition = false;
    for (const auto& entry : *textures)
    {
        if (entry.first == 0u)
        {
            if (foundBase)
                return false;
            foundBase = true;
            base = entry.second._get();
        }
        else if (position && entry.first == 1u)
        {
            if (foundPosition)
                return false;
            foundPosition = true;
            const CTexture* texture = entry.second._get();
            if (texture == nullptr || texture->cName.c_str() == nullptr ||
                std::strcmp(texture->cName.c_str(), "$user$position") != 0)
                return false;
        }
        else
        {
            return false;
        }
    }
    return foundBase && base != nullptr && (!position || foundPosition);
}

inline bool blendForPhase(
    const SPass& pass, level_particles::Phase phase, level_particles::Blend& out)
{
    if (!pass.state._get())
        return false;
    D3D_BLEND_DESC desc;
    dx10StateUtils::ResetDescription(desc);
    pass.state->state_code.UpdateDesc(desc);
    const D3D_BLEND& src = desc.RenderTarget[0].SrcBlend;
    const D3D_BLEND& dst = desc.RenderTarget[0].DestBlend;
    const auto& rt = desc.RenderTarget[0];
    if (desc.AlphaToCoverageEnable || desc.IndependentBlendEnable ||
        !rt.BlendEnable || rt.BlendOp != D3D_BLEND_OP_ADD ||
        rt.SrcBlendAlpha != src || rt.DestBlendAlpha != dst ||
        rt.BlendOpAlpha != D3D_BLEND_OP_ADD ||
        rt.RenderTargetWriteMask != D3D_COLOR_WRITE_ENABLE_ALL)
    {
        return false;
    }

    if (phase == level_particles::Phase::Additive)
    {
        if (src == D3D_BLEND_ONE && dst == D3D_BLEND_ONE)
        {
            out = level_particles::Blend::Add;
            return true;
        }
        if (src == D3D_BLEND_SRC_ALPHA && dst == D3D_BLEND_ONE)
        {
            out = level_particles::Blend::AlphaAdd;
            return true;
        }
        return false;
    }
    if (src != D3D_BLEND_SRC_ALPHA || dst != D3D_BLEND_INV_SRC_ALPHA)
        return false;
    out = level_particles::Blend::Alpha;
    return true;
}

inline bool depthForParticle(const SPass& pass)
{
    if (!pass.state._get())
        return false;
    D3D_DEPTH_STENCIL_DESC desc;
    dx10StateUtils::ResetDescription(desc);
    pass.state->state_code.UpdateDesc(desc);
    return desc.DepthEnable && desc.DepthFunc == D3D_COMPARISON_LESS_EQUAL &&
        desc.DepthWriteMask == D3D_DEPTH_WRITE_MASK_ZERO;
}

inline bool clampedSprite(const SPass& pass)
{
    const ref_constant constant = pass.constants._get() ? pass.constants->get("smp_base") : ref_constant{};
    if (!constant || !pass.state._get())
        return false;
    const int slot = static_cast<int>(constant->samp.index) - static_cast<int>(CTexture::rstPixel);
    if (slot < 0 || slot >= D3D_COMMONSHADER_SAMPLER_SLOT_COUNT)
        return false;
    D3D_SAMPLER_DESC samplers[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
    bool used[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT]{};
    for (auto& desc : samplers)
        dx10StateUtils::ResetDescription(desc);
    pass.state->state_code.UpdateDesc(samplers, used, CTexture::rstPixel);
    return used[slot] && level_preview::particleSpriteClamped(samplers[slot].AddressU, samplers[slot].AddressV);
}

// Named report only: the draw is still captured. The module draws the clamp.
inline void reportClampedSprite(const SPass& pass, const char* effect)
{
    if (level_backend::collecting() || !clampedSprite(pass))
        return;
    static level_preview::Reports reports;
    const char* source = effect ? effect : "-";
    if (const auto count = reports.sample("particle", "particle_clamp_unsupported",
            pass.vs->cName.c_str(), pass.ps->cName.c_str(), source))
        Msg("N7APPROX %u particle particle_clamp_unsupported %s %s bucket=%u source=%.80s", Device.dwFrame,
            pass.vs->cName.c_str(), pass.ps->cName.c_str(), count, source);
}

// Distortion materials are N8 (named gap), so each object left out is named once
// by its section (render thread only, bounded): the transparent walk calls this
// after an unknown pair was omitted (interactive only), the colour walk below for
// a distortion artefact's priority-1 pass (electra4, models\xdistortcolor). Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
inline void distortionNotDrawn(IRenderable* owner, const char* vsn)
{
    if (std::strncmp(vsn, "model_distort", 13) != 0)
        return;
    const CObject* object = owner ? smart_cast<CObject*>(owner) : nullptr;
    const char* name = object && object->cNameSect().c_str() ? object->cNameSect().c_str() : vsn;
    static std::unordered_set<std::string> seen;
    if (seen.size() < 64u && seen.emplace(name).second)
        Msg("R5VK collect NOT DRAWN %.64s", name);
}

inline void considerParticle(
    level_particles::Stream& stream,
    level_particles::Phase phase,
    uint32_t ordinal,
    const SPass* pass,
    dxRender_Visual* visual,
    uint64_t& totalQuads)
{
    if (level_live_bridge::state().failed)
        return;
    if (visual == nullptr)
    {
        failRow("particle_null_visual");
        return;
    }
    if (visual->Type != MT_PARTICLE_EFFECT)
        return;

    PS::CParticleEffect* effect = smart_cast<PS::CParticleEffect*>(visual);
    if (effect == nullptr)
    {
        failRow("particle_cast_failed");
        return;
    }
    if (ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_PARTICLES))
        return;
    if (effect->GetHandleEffect() < 0)
    {
        failRow("particle_effect_handle_invalid");
        return;
    }

    PAPI::Particle* particles = nullptr;
    uint32_t count = 0;
    PAPI::ParticleManager()->GetParticles(effect->GetHandleEffect(), particles, count);
    if (count == 0)
        return;
    if (particles == nullptr)
    {
        failRow("particle_storage_invalid");
        return;
    }
    if (effect->m_Def == nullptr || !effect->m_Def->m_Flags.is(PS::CPEDef::dfSprite))
        return;
    // The Vulkan module draws HUD and culled particles; DX12 does not.
    if (effect->GetHudMode() && !level_backend::collecting())
    {
        // visitOrdinal still consumes this slot. Never use the world projection for a HUD sprite.
        level_preview::unsupported(level_preview::Issue::Projection, "particle", "particle_hud_unsupported", failRow);
        return;
    }
    if (effect->m_Def->m_Flags.is(PS::CPEDef::dfCulling) && !level_backend::collecting())
    {
        level_preview::unsupported(level_preview::Issue::RenderState, "particle", "particle_cull_unsupported", failRow);
        return;
    }
    const level_preview::DrawFailure reject{"particle", failRow, pass, effect->m_Def->Name()};
    if (pass == nullptr)
    {
        reject("particle_pass_missing");
        return;
    }
    if (level_interactive::enabled() && (!pass->vs._get() || !pass->ps._get() ||
        !pass->vs->cName.c_str() || !pass->ps->cName.c_str())) {
        reject("particle_shader_missing");
        return;
    }
    if (!passName(pass->vs._get(), "particle") ||
        !passName(pass->ps._get(), phase == level_particles::Phase::Distortion
            ? "particle_distort" : "particle") ||
        liveHullOrDomain(*pass))
    {
        level_preview::unsupported(level_preview::Issue::Shader, "particle", "particle_shader_unsupported", failRow,
            pass->vs._get() ? pass->vs->cName.c_str() : nullptr, pass->ps._get() ? pass->ps->cName.c_str() : nullptr);
        return;
    }

    const CTexture* base = nullptr;
    const bool hasPosition = phase != level_particles::Phase::Distortion;
    if (!exactStages(*pass, hasPosition, base) ||
        base->cName.c_str() == nullptr)
    {
        // A missing second xadd texture leaves one explicit null t0.
        // Keep the additive draw and consume this ordinal without borrowing
        // the sprite texture or hiding a failed lookup of a named image.
        const auto* stages = pass->T._get();
        const char* shader = effect->m_Def->m_ShaderName.c_str();
        const char* textures = effect->m_Def->m_TextureName.c_str();
        if (stages && !stages->empty() && shader && textures && pass->state._get() &&
            level_preview::optionalParticleDistortion(!hasPosition, shader, textures,
                stages->size(), stages->front().first, stages->front().second._get() != nullptr) &&
            level_preview::omit(level_preview::Issue::PassLayout, "particle",
                "particle_distortion_unbound", pass->vs->cName.c_str(), pass->ps->cName.c_str(), reject.source))
            return;
        if (!level_interactive::enabled())
            Msg("LEVELPART stages phase=%u effect=%.80s shader=%.64s count=%u",
                static_cast<unsigned>(phase), reject.source ? reject.source : "-",
                shader ? shader : "-", stages ? static_cast<unsigned>(stages->size()) : 0u);
        reject("particle_stages_invalid");
        return;
    }

    level_particles::Blend blend{};
    if (level_interactive::enabled() && !pass->state._get()) {
        reject("particle_state_missing");
        return;
    }
    if (!blendForPhase(*pass, phase, blend))
    {
        level_preview::unsupported(level_preview::Issue::RenderState, "particle", "particle_blend_unsupported", failRow);
        return;
    }
    if (!depthForParticle(*pass))
    {
        level_preview::unsupported(level_preview::Issue::RenderState, "particle", "particle_depth_unsupported", failRow);
        return;
    }
    const std::shared_ptr<const level_model_surface::Image> image =
        level_model_images::resolve(base->cName.c_str());
    if (image == nullptr || !level_model_surface::validateImage(*image, false))
    {
        reject("particle_image_invalid");
        return;
    }
    if (count > kMaxQuadsPerDraw || totalQuads > kMaxQuadsTotal - count)
    {
        failRow("particle_quad_limit");
        return;
    }
    if (stream.draws.size() >= kMaxDraws)
    {
        failRow("particle_draw_limit");
        return;
    }
    if (ordinal >= kMaxOrdinals)
    {
        failRow("particle_ordinal_limit");
        return;
    }

    reportClampedSprite(*pass, effect->m_Def->Name());
    std::vector<FVF::LIT> source(static_cast<size_t>(count) * 4u);
    ParticleRenderStream(*effect, particles, source.data(), 0, count);

    level_particles::Draw draw{};
    draw.phase = phase;
    draw.blend = blend;
    draw.ordinal = ordinal;
    draw.image = image;
    draw.state = level_particles::drawState(effect->m_Def->m_Flags.is(PS::CPEDef::dfCulling),
        effect->m_Def->m_Flags.is(PS::CPEDef::dfCullCCW), clampedSprite(*pass), effect->GetHudMode());
    if (effect->GetHudMode() && !stream.hudViewProjection)
    {
        auto& matrix = stream.hudViewProjection.emplace();
        std::memcpy(matrix.data(), &Device.mFullTransform_hud2, sizeof(float) * 16);
    }
    draw.vertices.resize(source.size());
    std::memcpy(draw.vertices.data(), source.data(),
        source.size() * sizeof(level_particles::Vertex));
    totalQuads += count;
    stream.draws.push_back(std::move(draw));
}

inline void visitOrdinal(uint32_t& ordinal, const auto& item)
{
    if (ordinal >= kMaxOrdinals)
        failRow("particle_traverse_limit");
    else
        item();
    ++ordinal;
}

inline bool copyFogPlane(float out[4])
{
    if (g_pGamePersistent == nullptr ||
        g_pGamePersistent->Environment().CurrentEnv == nullptr)
        return false;

    Fvector4 plane;
    const Fmatrix& matrix = Device.mFullTransform;
    plane.x = -(matrix._14 + matrix._13);
    plane.y = -(matrix._24 + matrix._23);
    plane.z = -(matrix._34 + matrix._33);
    plane.w = -(matrix._44 + matrix._43);
    const float denominator =
        -1.0f / _sqrt(_sqr(plane.x) + _sqr(plane.y) + _sqr(plane.z));
    if (!std::isfinite(denominator))
        return false;
    plane.mul(denominator);

    const auto& environment = *g_pGamePersistent->Environment().CurrentEnv;
    const float nearPlane = environment.fog_near;
    const float inverseRange = 1.0f / (environment.fog_far - nearPlane);
    if (!std::isfinite(nearPlane) || !std::isfinite(inverseRange))
        return false;
    Fvector4 result;
    result.set(
        -plane.x * inverseRange,
        -plane.y * inverseRange,
        -plane.z * inverseRange,
        1.0f - (plane.w - nearPlane) * inverseRange);
    out[0] = result.x;
    out[1] = result.y;
    out[2] = result.z;
    out[3] = result.w;
    return std::isfinite(out[0]) && std::isfinite(out[1]) &&
        std::isfinite(out[2]) && std::isfinite(out[3]);
}

inline void harvest(R_dsgraph_structure& dsgraph, level_live_bridge::SunInput& out)
{
    if (!level_lighting_bridge::fx() || !level_lighting_bridge::active())
        return;
    if (level_live_bridge::state().failed || !out.stream.active || !out.wallmarks.active)
        return;
    if (!level_live_bridge::collecting())
    {
        failRow("particle_not_collecting");
        return;
    }
    if (dsgraph.context_id != CHW::IMM_CTX_ID)
    {
        failRow("particle_non_immediate_context");
        return;
    }
    if (out.wallmarks.generation == 0 ||
        out.wallmarks.generation != out.stream.generation)
    {
        failRow("particle_generation_mismatch");
        return;
    }

    out.particles = level_particles::Stream{};
    out.particles.active = true;
    out.particles.generation = out.wallmarks.generation;
    if (!copyFogPlane(out.particles.fogPlane))
    {
        failRow("particle_fog_plane_invalid");
        return;
    }

    uint64_t totalQuads = 0;
    try
    {
        uint32_t ordinal = 0;
        for (const auto& group : dsgraph.mapMatrixPasses[1][0])
        {
            if (group.second.items == nullptr)
            {
                failRow("particle_additive_group_invalid");
                return;
            }
            const SPass* drawPass = group.first;
            const char* vsn = drawPass && drawPass->vs._get() ? drawPass->vs->cName.c_str() : nullptr;
            for (const auto& item : *group.second.items)
            {
                if (vsn && item.pVisual && item.pVisual->Type != MT_PARTICLE_EFFECT)
                    distortionNotDrawn(item.pObject, vsn);
                visitOrdinal(ordinal, [&] {
                    considerParticle(out.particles, level_particles::Phase::Additive,
                        ordinal, group.first, item.pVisual, totalQuads);
                });
                if (level_live_bridge::state().failed)
                    return;
            }
        }

        ordinal = 0;
        std::vector<const R_dsgraph::mapSorted_T::value_type*> stack;
        stack.reserve(64);
        const auto* current = dsgraph.mapSorted.empty() ? nullptr : dsgraph.mapSorted.begin();
        while ((current != nullptr || !stack.empty()) && !level_live_bridge::state().failed)
        {
            while (current != nullptr)
            {
                stack.push_back(current);
                current = current->right;
            }
            current = stack.back();
            stack.pop_back();
            const SPass* pass = current->second.se != nullptr &&
                !current->second.se->passes.empty()
                ? current->second.se->passes[0]._get() : nullptr;
            visitOrdinal(ordinal, [&] {
                considerParticle(out.particles, level_particles::Phase::Sorted,
                    ordinal, pass, current->second.pVisual, totalQuads);
            });
            current = current->left;
        }
        if (level_live_bridge::state().failed)
            return;

        ordinal = 0;
        for (const auto& group : dsgraph.mapDistort)
        {
            if (group.second.items == nullptr)
            {
                failRow("particle_distortion_group_invalid");
                return;
            }
            for (const auto& item : *group.second.items)
            {
                visitOrdinal(ordinal, [&] {
                    considerParticle(out.particles, level_particles::Phase::Distortion,
                        ordinal, group.first, item.pVisual, totalQuads);
                });
                if (level_live_bridge::state().failed)
                    return;
            }
        }
    }
    catch (...)
    {
        failRow("particle_harvest_exception");
    }
}

} // namespace level_particle_bridge
