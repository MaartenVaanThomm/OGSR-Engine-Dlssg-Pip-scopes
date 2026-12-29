#pragma once

#include "../../Include/level_peaks.h"
// Interactive draw isolation by GPT-6.3 Astra (Codex). Strict diagnostics
// below describe replay. Draw-local rejection precedes the only append.
// N7 M4 fx wallmark producer (-level_fx, exact argv switch, D). Included from
// R4 translation units after stdafx.h / r4.h only: by r4_R_render.cpp at the
// sun consume site. Never include from a backend header.
//
// Scope: on the exact -level_fx arm (accepted only on top of -level_sun, see
// level_lighting_bridge.h) the same playback view that carries an active
// shadow stream also carries a passive level wallmark stream. Main and PiP
// alike; a loading preplay view never arms the sun consume and therefore
// never enters here. Without the switch nothing in this file runs and no
// unarmed mode, byte, draw order or validator changes.
//
// The harvest runs after SplitSun::consume and before
// level_live_bridge::commit, synchronously on the render thread in the
// immediate context: this view's immediate mapWmark is walked in its real
// front-to-back order exactly like r__dsgraph_render.cpp's
// sort_front_to_back_render_and_clean sees it - but strictly read-only. The
// map is neither cleared nor rendered; the later r_dsgraph_render_wmarks
// pass keeps its original bytes. The walk mirrors xr_fixed_map
// recurse_left_right over the public begin() node tree as a bounded local
// iterative in-order pass (a local LIFO stack, no recursion, no global or
// static scratch of any kind - every byte of state lives in the harvest
// frame or in the caller-local level_live_bridge::SunInput) and is guarded
// by a catch-all that poisons instead of propagating. Visits are bounded by
// level_wallmark::kMaxDraws; the stream never grows past it.
//
// Per item: the shared visuals binding of the live generation (registered by
// the level loader) with a valid normal ref, type 0 or 2 and its actual
// shaderId, cross-checked against the live catalog entry; the live visual
// itself re-proven against that same catalog (real Type word, real
// getLevelShaderId() and its real lv_normal ref, exactly the words the
// loader registered); a null owner and an exact identity transform; a
// single-pass element whose pass-0 SPass is exactly the wmark vertex shader
// and simple pixel shader pair, with at most empty hull/domain wrappers (a
// wrapper without a real shader, tested exactly like the model harvest,
// passes; a real hull or domain shader fails); the sole texture stage t0
// resolved through the shared level_gloss_loader name map without any
// append; and the exact blend and depth state proven on the CPU through the
// PUBLIC SimulatorStates::UpdateDesc(D3D_BLEND_DESC&) and
// UpdateDesc(D3D_DEPTH_STENCIL_DESC&) over local descriptors initialised by
// dx10StateUtils::ResetDescription - SrcBlend/DestBlend SRC_ALPHA /
// INV_SRC_ALPHA over ADD, alpha-to-coverage off, RGB write mask 7 and depth
// LESS_EQUAL with no write. No D3D call, no state mutation, no private
// mirror of the state recorder, no guess: anything else fails closed. The
// draw itself comes from the portable level_wallmark::select over the live
// catalogs, with distance2 = item.first and renderLod = calcLOD(item.first)
// exactly like render_item. Every failure emits one LEVELWMARK error row
// with a precise token, poisons the run through level_live_bridge::fail and
// abandons the stream; nothing throws out of the harvest. commit
// re-validates the whole stream with level_wallmark::validate before it
// joins the view next to receiver.
//
// Sampled views log one LEVELWMARK row (dev, play, main|pip, draw count and
// the six raw eye/direction float words as lowercase hex8) followed by one
// LEVELWMARKDRAW row per draw in Draw order (14 lowercase hex8 words:
// ordinal visual material vb ib stride baseVertex vertexCount firstIndex
// indexCount image uvOffset, then the raw distance2 bits and the raw signed
// lod bits), logged by level_live_bridge after the LEVELRECV rows. The eye
// is Device.vCameraPosition and the direction Device.vCameraDirection XYZ of
// this view; the generation is the shadow stream generation.
// Wallmark producer by GLM 5.3 Flash (Z.ai, T3 Code)

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../Include/level_catalog.h"
#include "../../Include/level_texture.h"
#include "../../Include/level_view.h"
#include "../../Include/level_wallmark.h"
#include "../xrRender/FBasicVisual.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "../xrRenderDX10/dx10StateUtils.h"
#include "level_gloss_loader.h"
#include "level_live_bridge.h"
#include "level_preview_bridge.h"

namespace level_wallmark_bridge
{

// One precise LEVELWMARK error row, then the run-wide poison through the
// live bridge, exactly like the weather producer's failure shape.
inline void failRow(const char* token)
{
    Msg("LEVELWMARK error %s", token ? token : "unknown");
    level_live_bridge::fail("wallmark_harvest_failed");
}

// Exact identity test of a wallmark transform, value comparison on the
// sixteen named members: no layout assumption, no tolerance, like the
// lighting bridge's identity projection test.
inline bool isIdentityMatrix(const Fmatrix& m)
{
    return m._11 == 1.0f && m._12 == 0.0f && m._13 == 0.0f && m._14 == 0.0f &&
        m._21 == 0.0f && m._22 == 1.0f && m._23 == 0.0f && m._24 == 0.0f &&
        m._31 == 0.0f && m._32 == 0.0f && m._33 == 1.0f && m._34 == 0.0f &&
        m._41 == 0.0f && m._42 == 0.0f && m._43 == 0.0f && m._44 == 1.0f;
}

// One mapWmark item, visited in the real front-to-back order. Every
// unsupported or bad input fails closed with one precise token; the stream
// is never approximated and nothing throws. The stream is the caller-local
// SunInput member the walk fills; no global state exists here.
inline void levelWallmarkItem(level_wallmark::Stream& stream, const R_dsgraph::mapSorted_T::value_type& item)
{
    if (level_live_bridge::state().failed)
        return;
    level_peaks::note(level_peaks::List::wallmark, stream.draws.size() + 1, level_wallmark::kMaxDraws);
    if (stream.draws.size() >= level_wallmark::kMaxDraws)
    {
        failRow("wm_draw_limit");
        return;
    }

    // Shared visuals binding of this view's generation: the level loader
    // registers every level visual, so an unmapped wallmark visual is a hard
    // error, never a silent skip.
    if (item.second.pVisual == nullptr)
    {
        failRow("wm_null_visual");
        return;
    }
    const level_live_bridge::State& live = level_live_bridge::state();
    const auto found = live.visuals.find(item.second.pVisual);
    if (found == live.visuals.end())
    {
        failRow("wm_visual_unmapped");
        return;
    }
    const level_live_bridge::Binding& binding = found->second;
    if (binding.generation != live.generation || live.generation == 0)
    {
        failRow("wm_generation_mismatch");
        return;
    }
    level_preview::DrawFailure reject{"wallmark", failRow};
    if (!binding.normal.valid)
    {
        reject("wm_normal_ref_invalid");
        return;
    }
    if (binding.type != level_wallmark::kTypeFull && binding.type != level_wallmark::kTypeProgressive)
    {
        reject("wm_visual_type_unsupported");
        return;
    }
    if (binding.shaderId == 0)
    {
        reject("wm_shader_id_zero");
        return;
    }

    // Wallmarks in this stream are static identity draws of the level
    // geometry: a dynamic owner or a real transform is unsupported input.
    if (item.second.pObject != nullptr)
    {
        reject("wm_owner_unsupported");
        return;
    }
    if (!isIdentityMatrix(item.second.Matrix))
    {
        reject("wm_transform_not_identity");
        return;
    }

    // Pass 0 of a single-pass element: the actual wallmark SPass with the
    // exact wmark vertex shader + simple pixel shader pair.
    if (item.second.se == nullptr)
    {
        reject("wm_null_shader_element");
        return;
    }
    if (item.second.se->passes.size() != 1)
    {
        if (item.second.se->passes.size() < 2u ||
            !level_preview::omit(level_preview::Issue::PassLayout, "wallmark", "wm_single_pass_required"))
            reject("wm_single_pass_required");
        return;
    }
    const SPass* pass = item.second.se->passes[0]._get();
    reject.pass = pass;
    if (pass == nullptr)
    {
        reject("wm_null_pass");
        return;
    }
    const SPS* ps = pass->ps._get();
    if (ps == nullptr || ps->cName.c_str() == nullptr)
    {
        reject("wm_pass_shader_missing");
        return;
    }
    const SVS* vs = pass->vs._get();
    if (vs == nullptr || vs->cName.c_str() == nullptr)
    {
        reject("wm_vertex_shader_missing");
        return;
    }
    if (std::strcmp(vs->cName.c_str(), "wmark") != 0 || std::strcmp(ps->cName.c_str(), "simple") != 0)
    {
        level_preview::unsupported(level_preview::Issue::Shader, "wallmark", "wm_pass_shader_pair_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }
    // An empty stage wrapper is fine; a real hull or domain shader is not,
    // tested exactly like the model harvest does.
    const SHS* hs = pass->hs._get();
    if (hs != nullptr && hs->present)
    {
        level_preview::unsupported(level_preview::Issue::Shader, "wallmark", "wm_hull_shader_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }
    const SDS* ds = pass->ds._get();
    if (ds != nullptr && ds->present)
    {
        level_preview::unsupported(level_preview::Issue::Shader, "wallmark", "wm_domain_shader_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }

    // The sole texture stage is t0, resolved through the shared gloss loader
    // name map without any append: an unmapped image is a hard error.
    if (!pass->T._get() || pass->T->size() != 1 || (*pass->T)[0].first != 0)
    {
        reject("wm_stage_not_sole_t0");
        return;
    }
    const CTexture* tex = (*pass->T)[0].second._get();
    if (tex == nullptr)
    {
        reject("wm_stage_null");
        return;
    }
    const std::string name = level_gloss_loader::normalizeName(tex->cName.c_str());
    if (name.empty())
    {
        reject("wm_stage_bad_name");
        return;
    }
    const level_gloss_loader::State& gloss = level_gloss_loader::state();
    const auto image = gloss.nameToId.find(name);
    if (image == gloss.nameToId.end())
    {
        reject("wm_image_unmapped");
        return;
    }

    // Exact blend and depth proof on the CPU only: two local descriptors
    // with the stock reset defaults, filled by the public
    // SimulatorStates::UpdateDesc implementations. No D3D call, no state
    // mutation, no private mirror of the recorder, no guess.
    if (pass->state._get() == nullptr)
    {
        reject("wm_state_missing");
        return;
    }
    D3D_BLEND_DESC blend;
    dx10StateUtils::ResetDescription(blend);
    pass->state->state_code.UpdateDesc(blend);
    const auto& rt0 = blend.RenderTarget[0];
    if (!rt0.BlendEnable || rt0.SrcBlend != D3D_BLEND_SRC_ALPHA ||
        rt0.DestBlend != D3D_BLEND_INV_SRC_ALPHA || rt0.BlendOp != D3D_BLEND_OP_ADD ||
        blend.AlphaToCoverageEnable)
    {
        level_preview::unsupported(level_preview::Issue::RenderState, "wallmark", "wm_blend_state_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }
    if (rt0.RenderTargetWriteMask !=
        (D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE))
    {
        level_preview::unsupported(level_preview::Issue::RenderState, "wallmark", "wm_write_mask_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }
    D3D_DEPTH_STENCIL_DESC depth;
    dx10StateUtils::ResetDescription(depth);
    pass->state->state_code.UpdateDesc(depth);
    if (!depth.DepthEnable || depth.DepthFunc != D3D_COMPARISON_LESS_EQUAL ||
        depth.DepthWriteMask != D3D_DEPTH_WRITE_MASK_ZERO)
    {
        level_preview::unsupported(level_preview::Issue::RenderState, "wallmark", "wm_depth_state_unsupported", failRow, vs->cName.c_str(), ps->cName.c_str());
        return;
    }

    // The binding must describe the live catalog entry the draw resolves
    // from, and the live visual must still be that entry: its real Type
    // word, real level shader id and its real normal ref, exactly the words
    // the loader registered - never a stale binding, never a cast guess.
    const level_catalog::Catalog& cat = level_catalog::instance();
    const level_catalog::VisualEntry* entry = cat.findVisual(binding.visual);
    if (entry == nullptr || entry->shaderId != binding.shaderId)
    {
        reject("wm_shader_id_mismatch");
        return;
    }
    if (entry->type != binding.type)
    {
        reject("wm_visual_meta_mismatch");
        return;
    }
    const Fvisual* mesh = smart_cast<const Fvisual*>(item.second.pVisual);
    if (mesh == nullptr)
    {
        reject("wm_visual_cast_failed");
        return;
    }
    if (static_cast<uint32_t>(mesh->Type) != entry->type)
    {
        reject("wm_visual_type_mismatch");
        return;
    }
    if (mesh->getLevelShaderId() != entry->shaderId)
    {
        reject("wm_shader_id_mismatch");
        return;
    }
    if (!level_view::geometryRefsMatch(entry->normal.ref, mesh->lv_normal))
    {
        reject("wm_normal_ref_mismatch");
        return;
    }

    const float distance2 = item.first;
    if (!std::isfinite(distance2) || distance2 < 0.f)
    {
        reject("wm_bad_distance");
        return;
    }

    level_wallmark::Draw draw{};
    if (!level_wallmark::select(cat, level_texture::instance(),
            static_cast<uint32_t>(stream.draws.size()), binding.visual, image->second,
            distance2, calcLOD(item.first), draw))
    {
        reject("wm_select_failed");
        return;
    }
    stream.draws.push_back(draw);
}

// Passive mapWmark harvest of this view: called after SplitSun::consume and
// before level_live_bridge::commit. Arms only on the exact -level_fx run
// with an active shadow stream (main and PiP playback alike; a loading view
// never carries one); every unarmed path returns before touching anything.
// The walk mirrors xr_fixed_map recurse_left_right (left, node, right from
// the public begin() root) as a bounded local iterative in-order pass with a
// local LIFO stack: no recursion, no statics, no global mutable scratch -
// every byte lives in this frame or in out. Guarded by a catch-all that
// poisons instead of propagating.
inline void harvest(R_dsgraph_structure& dsgraph, level_live_bridge::SunInput& out)
{
    if (!level_lighting_bridge::fx() || !level_lighting_bridge::active())
        return;
    if (level_live_bridge::state().failed || !out.stream.active)
        return;
    if (!level_live_bridge::collecting())
    {
        failRow("wm_not_collecting");
        return;
    }
    if (dsgraph.context_id != CHW::IMM_CTX_ID)
    {
        failRow("wm_non_immediate_context");
        return;
    }
    const uint32_t generation = level_live_bridge::state().generation;
    if (generation == 0)
    {
        failRow("wm_no_generation");
        return;
    }
    if (!level_gloss_loader::state().ready)
    {
        failRow("wm_gloss_not_ready");
        return;
    }

    out.wallmarks = level_wallmark::Stream{};
    out.wallmarks.active = true;
    out.wallmarks.generation = generation;
    out.wallmarks.eye[0] = Device.vCameraPosition.x;
    out.wallmarks.eye[1] = Device.vCameraPosition.y;
    out.wallmarks.eye[2] = Device.vCameraPosition.z;
    out.wallmarks.direction[0] = Device.vCameraDirection.x;
    out.wallmarks.direction[1] = Device.vCameraDirection.y;
    out.wallmarks.direction[2] = Device.vCameraDirection.z;

    // Validate shift values are finite and in [0,1] at producer.
    if (!std::isfinite(ps_r__WallmarkSHIFT) || ps_r__WallmarkSHIFT < 0.f || ps_r__WallmarkSHIFT > 1.f ||
        !std::isfinite(ps_r__WallmarkSHIFT_V) || ps_r__WallmarkSHIFT_V < 0.f || ps_r__WallmarkSHIFT_V > 1.f)
    {
        failRow("wm_bad_shift");
        return;
    }

    // Replicate WallmarksEngine.cpp:403-412 EXACT Fmatrix operations for viewProjection.
    // Copy Device.mProject, ._43 subtract live ps_r__WallmarkSHIFT.
    Fmatrix proj = Device.mProject;
    proj._43 -= ps_r__WallmarkSHIFT;
    // Shifted camera via mad using ps_r__WallmarkSHIFT_V and .build_camera_dir with Device.vCameraDirection/Top.
    Fvector mViewPos;
    mViewPos.mad(Device.vCameraPosition, Device.vCameraDirection, ps_r__WallmarkSHIFT_V);
    Fmatrix view;
    view.build_camera_dir(mViewPos, Device.vCameraDirection, Device.vCameraTop);
    // Combined.mul(proj,view) as backend m_vp, copy via memcpy.
    Fmatrix combined;
    combined.mul(proj, view);
    std::memcpy(out.wallmarks.viewProjection, &combined, sizeof(out.wallmarks.viewProjection));

    try
    {
        std::vector<const R_dsgraph::mapSorted_T::value_type*> stack;
        stack.reserve(64);
        const R_dsgraph::mapSorted_T::value_type* current =
            dsgraph.mapWmark.empty() ? nullptr : dsgraph.mapWmark.begin();
        uint32_t visits = 0;
        while ((current != nullptr || !stack.empty()) && !level_live_bridge::state().failed)
        {
            level_peaks::note(level_peaks::List::wallmark_visit, visits + 1, level_wallmark::kMaxDraws);
            if (visits >= level_wallmark::kMaxDraws)
            {
                failRow("wm_traverse_limit");
                break;
            }
            while (current != nullptr)
            {
                stack.push_back(current);
                current = current->left;
            }
            current = stack.back();
            stack.pop_back();
            levelWallmarkItem(out.wallmarks, *current);
            ++visits;
            current = current->right;
        }
    }
    catch (...)
    {
        level_recover::latch().fatal();
        failRow("wm_harvest_exception");
    }
}

} // namespace level_wallmark_bridge
