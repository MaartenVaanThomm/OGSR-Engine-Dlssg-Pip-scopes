#pragma once
// N7 M4 local-light receiver producer (D). Included from r4_R_render.cpp
// after stdafx.h / r4.h only: harvests one volume per shadowed local light
// of the same playback view into the caller-local SunInput::local. Never
// include from a backend header.
//
// Scope: on the exact -level_fx arm (accepted only on top of -level_sun, see
// level_lighting_bridge.h) the same playback view that carries the active
// meadow stream also carries a passive local-light stream. Main and PiP
// alike; a loading preplay view never arms the sun consume and therefore
// never enters here. Without the switch nothing in this file runs and no
// unarmed mode, byte, draw order or validator changes.
//
// The harvest runs synchronously on the render thread in the immediate
// context, right after the meadow harvest and before
// level_live_bridge::commit: it pins the R4 accumulation settings, copies
// and re-sorts the live Lights.package exactly like the lighting producer
// (the source package is never mutated), then walks every sorted
// v_shadowed entry in order as a pilot (PiP and omniparts included; no
// vis_update, occlusion, svis, render, submit, flush or D3D, no camera or LP
// change, no R4 input injection). Per light: real optimize_smap_size, one
// independent context (fresh from the renderer, released exactly once via
// the guard below on every path), the r2_R_lights.cpp:39-47 graph setup,
// then collectShadowGraph with local=true, the sun wind image and the real
// light combine into a fresh Cascade, plus the shadow/lmap receivers in the
// exact r4_rendertarget_accum_spot.cpp mul order (shadow normalized to the
// standalone tile with pos 0 and the edge size, lmap keeping the R4 .5/3072
// atlas shift). Every failure emits one bounded LEVELLOCALREJECT row plus
// the run poison through level_live_bridge::fail; nothing throws out of the
// harvest.
//
// Per light the live shader resolves exactly like accum_spot: L->s_point
// for an OmniFace face, L->s_spot for a Spot, falling back to the matching
// Target accumulator when the light carries none. SE_L_NORMAL pass0 must be
// the exact accum_omni_normal / accum_spot_normal PS with no active hull or
// domain stage (inactive wrappers allowed); the pixel stages must be exactly
// 0 $user$smap_lights, 1 $user$position, 2 $user$albedo (omni) or the actual
// spot cookie (Spot) with 3 $user$albedo, and no other pixel stage. The
// cookie resolves through the shared model image cache with no file name
// pins: at most two distinct resolved 2D images per view when shadowed
// Spots exist (cookie then cookie2 with its mask bit per volume), none
// when the prefix holds OmniFace only. Resolves of one texture under
// different names canonicalize onto cookie by identical full content (name
// ignored); equal hash with any content or metadata mismatch fails closed.
//
// All candidates are retained, including empty graphs (a graph with no
// statics/trees/models simply shades nothing in R4). Counts are capped
// before any reserve (at most 64 volumes); no per-frame mesh rehash runs
// here, the commit re-validates the joined stream with
// level_local::validate(..., false).
//
// Sampled views log one LEVELLOCAL row after the meadow rows (dev, play,
// main|pip, volume count, cookie hash16 with 0 as sixteen zeroes, plus for
// two-cookie views only cookie2 hash16 and mask hex16), then one
// LEVELLOCALVOL row per volume (dev, play, view, ordinal, edge, statics,
// tree batches, tree instances, models, then the 16 transform words as
// lowercase hex8) and two LEVELLOCALMAT rows per volume (dev, play, view,
// ordinal, shadow then 16 words, then dev, play, view, ordinal, lmap then
// 16 words, all lowercase hex8), all exact memcpy with no prefixes; see
// the live bridge log block.
//
// Local-light harvest by Muse Spark 1.3 (Meta, T3 Code), following its
// read-only CPU pilot walk n7-local-walk74. LEVELOG grammar correction
// by Muse Code powered by muse-ember-1.0 (Meta, T3 Code).

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../Include/level_local.h"
#include "level_interactive.h"
#include "level_pin_setting.h"
#include "../xrRender/light_package.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "level_lighting_bridge.h"
#include "level_live_bridge.h"
#include "level_model_images.h"
#include "level_shadow_bridge.h"
#include "r2_types.h"
#include "r4_rendertarget.h"

class CRender;

namespace level_local_bridge
{

// One bounded LEVELLOCALREJECT row for one failed light (or no light yet),
// then the run-wide poison through the live bridge. Names are truncated,
// the reason is a literal with the offending PS or texture stage/name when
// relevant, never a pointer.
inline void rejectRow(uint32_t dev, uint32_t play, bool pip, uint32_t idx, const char* reason)
{
    Msg("LEVELLOCALREJECT %u %u %s %u %.128s", dev, play, pip ? "pip" : "main", idx,
        reason != nullptr ? reason : "unknown");
    level_live_bridge::fail("local_harvest_failed");
}

namespace detail
{

// Volume index used before any candidate exists (settings pins, empty
// package): explicit, never confused with a real ordinal.
constexpr uint32_t kNoVolume = 0xFFFFFFFFu;

// r2_ls_depth_scale and r2_ls_depth_bias as the receivers are computed from them.
constexpr uint32_t kDepthScaleBits = 0x3f800054u;
constexpr uint32_t kDepthBiasBits = 0xb851b717u;

inline const char* wantPs(bool omni) noexcept
{
    return omni ? "accum_omni_normal" : "accum_spot_normal";
}

// Fresh-context guard: the harvested graph is transient (only its Cascade
// survives in the stream), so the context releases exactly once on every
// path below, including exceptions. Never releases the immediate context:
// alloc_context never hands it out.
struct ContextGuard
{
    CRender* renderer = nullptr;
    uint32_t ctx = 0;
    bool armed = false;
    ~ContextGuard()
    {
        if (armed && renderer != nullptr)
            renderer->release_context(ctx);
    }
};

} // namespace detail

inline level_pinned::PerSetting& shadowEdgeNote()
{
    static level_pinned::PerSetting note;
    return note;
}

// One shadowed candidate in sorted order: validate its live shader and pixel
// stages, walk its graph on a fresh context and append the volume. False on
// the first invalid input with exactly one reject row; the caller stops.
// thirdCookie: the lowest hash of this view's cookie names beyond two, 0 without one.
inline bool considerLight(light* L, uint32_t idx, CRender& renderer, level_local::Stream& stream,
    uint32_t dev, uint32_t play, bool pip, uint32_t windImage,
    std::shared_ptr<const level_model_surface::Image>* aliasMemo = nullptr, uint64_t* thirdCookie = nullptr)
{
    char why[128]{};
    auto reject = [&](const char* token, const char* extra) -> bool {
        if (extra != nullptr && extra[0] != '\0')
            std::snprintf(why, sizeof(why), "%s:%.64s", token, extra);
        else
            std::snprintf(why, sizeof(why), "%s", token);
        why[sizeof(why) - 1] = '\0';
        rejectRow(dev, play, pip, idx, why);
        return false;
    };
    if (L == nullptr)
        return reject("null_light", nullptr);
    const bool omni = (L->flags.type == IRender_Light::OMNIPART);
    if (!omni && L->flags.type != IRender_Light::SPOT)
        return reject("unexpected_type", nullptr);
    if (!L->flags.bShadow)
        return reject("unshadowed_candidate", nullptr);

    // Real projection for this frame: rebuilds view/project/combine and the
    // tile edge exactly like the R4 smap path.
    L->optimize_smap_size();

    // A console change of ssfx_shadows can leave the edge (also the cached one of the
    // last frame) outside the range. Interactive play clamps it where the matrices, the
    // volume and the next frame read it; the projection does not depend on the size.
    if (!stream.sizes.accepts(L->X.S.size) && level_pin::allowed())
    {
        L->X.S.size = stream.sizes.clampEdge(L->X.S.size);
        if (shadowEdgeNote().report())
            Msg("%s", vk_not_drawn::line("ssfx_shadows", nullptr).c_str());
    }

    const uint32_t edge = L->X.S.size;
    if (!stream.sizes.accepts(edge))
    {
        char edgeText[16]{};
        std::snprintf(edgeText, sizeof(edgeText), "%u", edge);
        return reject("edge_range", edgeText);
    }

    // Live shader exactly like accum_spot: the light's own Spot/OmniFace
    // pair, falling back to the matching Target accumulator.
    ref_shader shader = omni ? L->s_point : L->s_spot;
    if (!shader)
        shader = omni ? renderer.Target->borrowed_accum_point() : renderer.Target->borrowed_accum_spot();
    Shader* held = shader._get();
    if (held == nullptr)
        return reject("shader_missing", nullptr);
    ShaderElement* se = held->E[SE_L_NORMAL]._get();
    if (se == nullptr)
        return reject("shader_element_missing", nullptr);
    if (se->passes.size() != 1u)
    {
        char passText[16]{};
        std::snprintf(passText, sizeof(passText), "%u", static_cast<unsigned>(se->passes.size()));
        return reject("pass_count", passText);
    }
    const SPass* pass = se->passes[0]._get();
    if (pass == nullptr)
        return reject("null_pass", nullptr);
    const SPS* ps = pass->ps._get();
    const char* psn = (ps != nullptr && ps->cName.c_str() != nullptr && ps->cName.c_str()[0] != '\0')
        ? ps->cName.c_str()
        : nullptr;
    if (psn == nullptr)
        return reject("pass_shader_missing", nullptr);
    // A real hull or domain stage never belongs to a depth pair; the null
    // "null" wrappers every compiled pass carries stay allowed.
    const SHS* hs = pass->hs._get();
    const SDS* ds = pass->ds._get();
    if ((hs != nullptr && hs->present) || (ds != nullptr && ds->present))
        return reject("hsds_present", psn);
    if (std::strcmp(psn, detail::wantPs(omni)) != 0)
        return reject("ps_mismatch", psn);

    // Exact pixel stage set, matched by stage index (the reflection
    // register), never by position: 0 smap, 1 position, 2 albedo-or-cookie
    // (Spot adds 3 albedo). The compiled VS samples nothing, so these are
    // all pixel stages; anything else fails closed.
    const STextureList* stages = pass->T._get();
    if (stages == nullptr)
        return reject("stages_missing", psn);
    const uint32_t wantCount = omni ? 3u : 4u;
    if (stages->size() != wantCount)
    {
        char countText[16]{};
        std::snprintf(countText, sizeof(countText), "%u", static_cast<unsigned>(stages->size()));
        return reject("stage_count", countText);
    }
    const char* got[4] = {};
    for (const auto& entry : *stages)
    {
        if (entry.first >= wantCount || got[entry.first] != nullptr)
        {
            char stageText[16]{};
            std::snprintf(stageText, sizeof(stageText), "%u", entry.first);
            return reject("stage_invalid", stageText);
        }
        const CTexture* tex = entry.second._get();
        const char* raw = (tex != nullptr) ? tex->GetName() : nullptr;
        if (raw == nullptr || raw[0] == '\0')
        {
            char stageText[16]{};
            std::snprintf(stageText, sizeof(stageText), "%u", entry.first);
            return reject("stage_name_missing", stageText);
        }
        got[entry.first] = raw;
    }
    for (uint32_t s = 0; s < wantCount; ++s)
    {
        if (got[s] == nullptr)
        {
            char stageText[16]{};
            std::snprintf(stageText, sizeof(stageText), "%u", s);
            return reject("stage_missing", stageText);
        }
    }
    if (std::strcmp(got[0], r2_RT_smap_lights) != 0)
        return reject("stage0_name", got[0]);
    if (std::strcmp(got[1], r2_RT_P) != 0)
        return reject("stage1_name", got[1]);
    if (omni)
    {
        if (std::strcmp(got[2], r2_RT_albedo) != 0)
            return reject("stage2_name", got[2]);
    }
    else
    {
        // The actual spot cookie by its bound name, resolved through the
        // shared model image cache with no file name pins. At most two
        // distinct image identities per view: the first Spot keeps cookie,
        // the first new distinct Spot takes cookie2 (mask bit idx set),
        // later Spots reuse either by resolved identity, a third distinct
        // image fails closed.
        if (std::strcmp(got[3], r2_RT_albedo) != 0)
            return reject("stage3_name", got[3]);
        std::shared_ptr<const level_model_surface::Image> image = level_model_images::resolve(got[2]);
        if (image == nullptr)
            return reject("cookie_missing", got[2]);
        if (!level_model_surface::validateImage(*image, false))
            return reject("cookie_invalid", got[2]);
        if (idx >= level_local::kMaxVolumes)
            return reject("cookie_mismatch", got[2]);
        // One texture under different names resolves to distinct shared images
        // with identical content: canonicalize onto cookie by full content
        // (name ignored), so an alias never opens cookie2. Equal hash with
        // any content or metadata mismatch fails closed as a hash collision.
        // aliasMemo holds the one proven alias of this view, so repeats of
        // its pointer skip the full byte compare; it dies with this harvest,
        // never across frames.
        switch (level_local::placeCookie(stream.cookie, stream.cookie2, image, aliasMemo)) {
        case level_local::CookieSlot::first:
            break;
        case level_local::CookieSlot::second:
            stream.cookie2Mask.set(idx);
            break;
        case level_local::CookieSlot::collision:
            return reject("cookie_hash_collision", got[2]);
        case level_local::CookieSlot::third: {
            // Interactive play draws this lamp with the first cookie; a replay refuses.
            if (!level_pin::allowed())
                return reject("cookie_mismatch", got[2]);
            if (thirdCookie) // named once the whole view is known
            {
                const uint64_t name = std::hash<std::string_view>{}(got[2] ? got[2] : "") | 1u;
                if (!*thirdCookie || name < *thirdCookie)
                    *thirdCookie = name;
            }
            break;
        }
        }
    }

    // Fresh graph for this candidate only, released exactly once via the
    // guard on every path below. No svis, no occlusion state, no D3D.
    const uint32_t ctx = renderer.alloc_context();
    detail::ContextGuard guard{&renderer, ctx, true};
    R_dsgraph_structure& graph = renderer.get_context(ctx);
    graph.phase = CRender::PHASE_SMAP_LIGHTS;
    graph.r_pmask(true, false);
    CFrustum frustum;
    frustum.CreateFromMatrix(L->X.S.combine, FRUSTUM_P_ALL & (~FRUSTUM_P_NEAR));
    graph.max_render_distance = std::max(30.f, L->get_range() + 20.f);
    graph.build_subspace(L->spatial.sector_id, frustum, L->X.S.combine, L->position, TRUE);

    level_shadow::Cascade cascade{};
    uint32_t pending = 0;
    if (!level_shadow_bridge::collectShadowGraph(graph, ctx, L->X.S.combine, windImage,
            dev, play, pip, cascade, pending, true))
        return false;

    // Receivers in the exact r4_rendertarget_accum_spot.cpp mul order.
    // Shadow maps camera view to the standalone tile: atlas placement is 1px
    // (pos 0) and the size is this light's edge, so
    // view_dim=(edge-2)/edge and view_sx=view_sy=1/edge with the .5/edge
    // texel shift. Lmap keeps the R4 half-texel atlas shift. All words memcpy.
    Fmatrix m_Shadow, m_Lmap;
    {
        // The harvest accepts only the pinned words, or draws with them (level_pin).
        const float depthScale = std::bit_cast<float>(detail::kDepthScaleBits);
        const float depthBias = std::bit_cast<float>(detail::kDepthBiasBits);
        const float edgeF = static_cast<float>(edge);
        const float shadowTexel = .5f / edgeF;
        const float shadowDim = (edgeF - 2.f) / edgeF;
        const float shadowOff = 1.f / edgeF;
        const Fmatrix shadowAdjust = {shadowDim / 2.f, 0.f, 0.f, 0.f,
            0.f, -shadowDim / 2.f, 0.f, 0.f,
            0.f, 0.f, depthScale, 0.f,
            shadowDim / 2.f + shadowOff + shadowTexel,
            shadowDim / 2.f + shadowOff + shadowTexel, depthBias, 1.f};
        Fmatrix xfView = L->X.S.view;
        Fmatrix xfProject;
        xfProject.mul(shadowAdjust, L->X.S.project);
        m_Shadow.mul(xfView, Device.mInvView);
        m_Shadow.mulA_44(xfProject);

        const float atlasSize = static_cast<float>(RImplementation.o.lights_smapsize);
        const float lmapTexel = .5f / atlasSize;
        const Fmatrix lmapAdjust = {.5f, 0.f, 0.f, 0.f,
            0.f, -.5f, 0.f, 0.f,
            0.f, 0.f, depthScale, 0.f,
            .5f + lmapTexel, .5f + lmapTexel, depthBias, 1.f};
        xfProject.mul(lmapAdjust, L->X.S.project);
        m_Lmap.mul(xfView, Device.mInvView);
        m_Lmap.mulA_44(xfProject);
    }

    level_local::Volume volume{};
    volume.ordinal = idx;
    volume.edge = edge;
    volume.graph = std::move(cascade);
    static_assert(sizeof(volume.shadow) == sizeof(m_Shadow), "shadow receiver must copy 16 words");
    static_assert(sizeof(volume.lmap) == sizeof(m_Lmap), "lmap receiver must copy 16 words");
    std::memcpy(volume.shadow, &m_Shadow, sizeof(volume.shadow));
    std::memcpy(volume.lmap, &m_Lmap, sizeof(volume.lmap));
    stream.volumes.push_back(std::move(volume));
    return true;
}

// Passive shadowed-local-light harvest of this view: called right after the
// meadow harvest and before level_live_bridge::commit. Arms on the exact
// -level_fx run with an active shadow stream and an active meadow stream of
// the same generation (main and PiP playback alike; a loading view never
// carries either); every unarmed path returns before touching anything. The
// source package is copied and sorted exactly like the lighting producer,
// never mutated; the sorted shadowed prefix is walked in order with the real
// per-light projection. The graph maps are never cleared, never rendered
// and never mutated. Guarded by a catch-all that poisons instead of
// propagating.
inline void harvest(CRender& renderer, R_dsgraph_structure& dsgraph, level_live_bridge::SunInput& out,
    uint32_t dev, uint32_t play, bool pip)
{
    if (!level_lighting_bridge::fx() || !level_lighting_bridge::active())
        return;
    if (level_live_bridge::state().failed || !out.stream.active || !out.meadow.active)
        return;
    if (!level_live_bridge::collecting())
    {
        rejectRow(dev, play, pip, detail::kNoVolume, "local_not_collecting");
        return;
    }
    if (dsgraph.context_id != CHW::IMM_CTX_ID)
    {
        rejectRow(dev, play, pip, detail::kNoVolume, "local_non_immediate_context");
        return;
    }
    if (out.meadow.generation == 0 || out.meadow.generation != out.stream.generation)
    {
        rejectRow(dev, play, pip, detail::kNoVolume, "local_generation_mismatch");
        return;
    }

    out.local = level_local::Stream{};
    out.local.active = true;
    out.local.generation = out.meadow.generation;

    // Genuine wind image of this view, exactly like the sun stream binds it.
    const uint32_t windImage = out.stream.wind.image;

    uint32_t idx = 0;
    try
    {
        // Pinned R4 accumulation settings: the runtime values the receivers
        // below are computed from, fail-closed on any deviation.
        if (level_interactive::enabled())
        {
            out.local.sizes.atlas = RImplementation.o.lights_smapsize;
            out.local.sizes.minimum = level_local::kPreviewMinEdge;
            if (ps_ssfx_shadows.y > static_cast<float>(level_local::kMaxEdge))
                out.local.sizes.array = level_local::kPreviewMaxEdge;
        }
        if (!out.local.sizes.valid() || RImplementation.o.lights_smapsize != out.local.sizes.atlas)
        {
            rejectRow(dev, play, pip, detail::kNoVolume, "smapsize_unpinned");
            return;
        }
        // Cull pin (blender_deffer_flat.cpp, Blender_BmmD.cpp SE_R2_SHADOW_LIGHTS):
        // SMAP_2SIDE on, SMAP_LIGHTS_2SIDE off.
        // Interactive play: vk_display_collect.h pins the two cull flags and names them.
        if ((!ps_r2_ls_flags.test(R2FLAG_SMAP_2SIDE) || ps_r2_ls_flags.test(R2FLAG_SMAP_LIGHTS_2SIDE)) &&
            !level_pin::allowed())
        {
            rejectRow(dev, play, pip, detail::kNoVolume, "culling_unpinned");
            return;
        }
        uint32_t scaleBits = 0;
        uint32_t biasBits = 0;
        static_assert(sizeof(scaleBits) == sizeof(ps_r2_ls_depth_scale),
            "depth scale pin must copy one word");
        static_assert(sizeof(biasBits) == sizeof(ps_r2_ls_depth_bias),
            "depth bias pin must copy one word");
        std::memcpy(&scaleBits, &ps_r2_ls_depth_scale, sizeof(scaleBits));
        std::memcpy(&biasBits, &ps_r2_ls_depth_bias, sizeof(biasBits));
        static level_pinned::Note scaleNote, biasNote, detailsNote;
        const bool scalePinned = level_pin::use(scaleNote, "r2_ls_depth_scale", scaleBits,
            scaleBits != detail::kDepthScaleBits);
        const bool biasPinned = level_pin::use(biasNote, "r2_ls_depth_bias", biasBits,
            biasBits != detail::kDepthBiasBits);
        if (scaleBits != detail::kDepthScaleBits && !scalePinned)
        {
            rejectRow(dev, play, pip, detail::kNoVolume, "depth_scale_unpinned");
            return;
        }
        if (biasBits != detail::kDepthBiasBits && !biasPinned)
        {
            rejectRow(dev, play, pip, detail::kNoVolume, "depth_bias_unpinned");
            return;
        }
        const bool details = ps_r2_ls_flags.test(R2FLAG_LIGHT_DETAILS) != FALSE;
        if (!level_pin::use(detailsNote, "r2_light_details", details, details) && details)
        {
            rejectRow(dev, play, pip, detail::kNoVolume, "light_details_enabled");
            return;
        }

        // Real live sort on a copy: the full R4 light tail captured before
        // any GPU occlusion, stable descending range inside each group. The
        // count cap runs before any reserve. (SSFX shadows/SSS off and sun
        // quality 0 are already pinned by the sun arm.)
        light_Package sorted = renderer.Lights.package;
        sorted.sort();
        // Preview overflow by GPT-6.3 Astra (Codex). Only trim this copy.
        // The lighting producer still emits the excess direct lights.
        size_t keep = 0;
        if (!level_lighting_bridge::shadowPrefix(sorted, keep))
        {
            rejectRow(dev, play, pip, detail::kNoVolume, "invalid_shadow_group");
            return;
        }
        if (keep < sorted.v_shadowed.size())
        {
            Msg("N7LIGHTBUDGET %u %s requested=%u kept=%u", dev, pip ? "pip" : "main",
                static_cast<unsigned>(sorted.v_shadowed.size()), static_cast<unsigned>(keep));
            sorted.v_shadowed.resize(keep);
        }
        if (sorted.v_shadowed.size() > level_local::kMaxVolumes)
        {
            rejectRow(dev, play, pip, detail::kNoVolume, "volume_count_limit");
            return;
        }
        out.local.volumes.reserve(sorted.v_shadowed.size());
        // Proven content alias of this view only (see considerLight): at most
        // one full byte compare per view no matter how often the alias
        // repeats, and no reference retained past this harvest.
        std::shared_ptr<const level_model_surface::Image> aliasMemo;
        uint64_t shadowSetting = 0;
        static_assert(sizeof(shadowSetting) == 2 * sizeof(ps_ssfx_shadows.x));
        std::memcpy(&shadowSetting, &ps_ssfx_shadows.x, sizeof(ps_ssfx_shadows.x));
        std::memcpy(reinterpret_cast<char*>(&shadowSetting) + sizeof(ps_ssfx_shadows.x), &ps_ssfx_shadows.y,
            sizeof(ps_ssfx_shadows.y));
        shadowEdgeNote().observe(shadowSetting);
        uint64_t thirdCookie = 0;
        for (light* L : sorted.v_shadowed)
        {
            if (!considerLight(L, idx, renderer, out.local, dev, play, pip, windImage, &aliasMemo, &thirdCookie))
                return;
            ++idx;
        }
        // Every view, clean ones included, so a cookie that returns is named again.
        static level_pinned::Note thirdNote[2];
        level_pin::use(thirdNote[pip ? 1 : 0], "local_light_cookie", thirdCookie, thirdCookie != 0);
        if (level_live_bridge::state().failed)
            return;
    }
    catch (...)
    {
        rejectRow(dev, play, pip, idx, "local_harvest_exception");
    }
}

} // namespace level_local_bridge
