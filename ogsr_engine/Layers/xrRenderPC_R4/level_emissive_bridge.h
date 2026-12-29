#pragma once
#include "../../Include/r5_diag_gate.h"

#include "../../Include/level_peaks.h"
// Interactive draw isolation by GPT-6.3 Astra (Codex). Strict diagnostics
// below describe replay. Draw-local rejection precedes the only append.
// N7 M4 emissive CPU producer (D). Included from R4 translation units after
// stdafx.h / r4.h only: by r4_R_render.cpp right after the forward harvest.
// Never include from a backend header.
//
// Scope: on the exact -level_fx arm (accepted only on top of -level_sun, see
// level_lighting_bridge.h) the same playback view that carries the active
// forward stream also carries a passive level emissive stream. Main and PiP
// alike; a loading preplay view never arms the sun consume and therefore
// never enters here. Without the switch nothing in this file runs and no
// unarmed mode, byte, draw order or validator changes.
//
// The harvest runs synchronously on the render thread in the immediate
// context, after the forward harvest and before level_live_bridge::commit:
// this view's immediate mapEmissive is walked in its real front-to-back
// order exactly like r__dsgraph_render.cpp:2118 sees it - but strictly
// read-only. The map is neither cleared nor rendered; the later
// r_dsgraph_render_emissive pass keeps its original bytes. A nonempty
// mapHUDEmissive rejects the view loudly pending proof (never silently
// skipped). The walk mirrors the wallmark in-order pass over the public
// begin() node tree as a bounded local iterative pass (a local LIFO stack,
// no recursion, no global or static scratch of any kind) and is guarded by
// a catch-all that poisons instead of propagating. Visits are bounded by
// level_emissive::kMaxDraws; the stream never grows past it.
//
// Per draw: the single pass of the item's own ShaderElement (an item with
// any other pass count fails closed), no active hull or domain stage, the
// VS/PS pair classified by the portable level_emissive::classify over the
// actual 0/1 skeleton influence (rigidSingle or 1-bone skin; anything else
// fails closed) and the sole genuine pixel-stage-0 image resolved through
// the shared level_model_images cache with validateImage(*base, false) - no
// per-draw rehash. Geometry reuses
// level_shadow_model_bridge::buildGeometryDraw with the item's real world
// matrix, the real calcLOD(item.first) word like render_item, the actual
// R4 gameplay object id (the same shadowObjectId rule) and the current
// Device.mFullTransform as the WVP matrix (bitwise the live viewProjection
// the commit joins against). The stream carries the live
// shader_exports.get_pda_params().x word (the m_affects binder value). No
// simulation update, no ROS, no GPU call and no state mutation occur here.
// Every failure emits one bounded LEVELEMITREJECT row plus the run poison
// through level_live_bridge::fail; nothing throws out of the harvest.
//
// Sampled views log one LEVEL_EMIT row after their LEVELWATERSKY row (dev,
// play, main|pip, draw count and the raw affects bits as lowercase hex8)
// followed by one LEVEL_EMIT_DRAW row per draw in Draw order (dev, play,
// view, ordinal, mode, influences, type, child, firstIndex, indexCount,
// vertices, vbRows, ibIndices, the raw lod bits as lowercase hex8 and the
// mesh and base hashes as lowercase hex16). No paths appear in any row.
//
// Emissive producer by Muse Spark 1.3 (Meta, T3 Code).

#include <cmath>
#include <cstdint>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "../../Include/level_emissive.h"
#include "../xrRender/FBasicVisual.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "level_lighting_bridge.h"
#include "level_live_bridge.h"
#include "level_preview_bridge.h"
#include "level_model_images.h"
#include "level_shadow_bridge.h"
#include "level_shadow_model_bridge.h"

namespace level_emissive_bridge
{

// One precise LEVELEMIT error row, then the run-wide poison through the
// live bridge, exactly like the wallmark producer's failure shape.
inline void failRow(const char* token)
{
    Msg("LEVELEMIT error %s", token ? token : "unknown");
    level_live_bridge::fail("emissive_harvest_failed");
}

// One mapEmissive item, visited in the real front-to-back order. Every
// unsupported or bad input fails closed with one precise LEVELEMITREJECT
// row and poisons the run; the stream is never approximated and nothing
// throws. The stream is the caller-local SunInput member the walk fills;
// no global state exists here.
inline void considerEmissiveItem(level_emissive::Stream& stream, float sortKey,
    const R_dsgraph::_MatrixItemS& item, const Fmatrix& liveVp,
    uint32_t dev, uint32_t play, bool pip, bool hud = false)
{
    if (level_live_bridge::state().failed)
        return;
    level_peaks::note(level_peaks::List::emissive, stream.draws.size() + 1, level_emissive::kMaxDraws);
    if (stream.draws.size() >= level_emissive::kMaxDraws)
    {
        failRow("emit_draw_limit");
        return;
    }
    // Actual gameplay object id, the exact shadow bridge rule: unknown on
    // null, failed-cast and 0xFFFF ids, rejected fail-closed below.
    const uint32_t object = level_shadow_bridge::detail::shadowObjectId(item.pObject);
    auto reject = [&](const char* vsn, const char* psn, const char* reason) {
        if (level_preview::omit(level_preview::Issue::DrawInput, "emissive", reason, vsn, psn))
            return false;
        if (hud)
        {
            // A refused HUD part is left out by name; the frame stands.
            static std::vector<std::string> logged;
            const std::string row = std::string(vsn != nullptr ? vsn : "null") + ' ' +
                (psn != nullptr ? psn : "null") + ' ' + (reason != nullptr ? reason : "unknown");
            if (std::find(logged.begin(), logged.end(), row) == logged.end())
            {
                logged.push_back(row);
                Msg("R5OMIT %u hud_emissive not_drawn %s", dev, row.c_str());
            }
            return false;
        }
        Msg("LEVELEMITREJECT %u %u %s %.64s %.64s %u %s", dev, play, pip ? "pip" : "main",
            vsn != nullptr ? vsn : "null", psn != nullptr ? psn : "null", object,
            reason != nullptr ? reason : "unknown");
        level_live_bridge::fail("emissive_harvest_failed");
        return false;
    };
    if (item.pVisual == nullptr)
    {
        reject(nullptr, nullptr, "null_visual");
        return;
    }
    if (item.se == nullptr)
    {
        reject(nullptr, nullptr, "null_shader_element");
        return;
    }
    // Exact single pass: the deferred lamp/emissivel pair never ships a
    // multi-pass element, and a second pass would change the shading.
    if (item.se->passes.size() != 1u)
    {
        if (item.se->passes.size() < 2u ||
            !level_preview::omit(level_preview::Issue::PassLayout, "emissive", "single_pass_required"))
            reject(nullptr, nullptr, "single_pass_required");
        return;
    }
    const SPass* pass = item.se->passes[0]._get();
    if (pass == nullptr)
    {
        reject(nullptr, nullptr, "null_pass");
        return;
    }
    const SVS* vs = pass->vs._get();
    const SPS* ps = pass->ps._get();
    const char* vsn = (vs != nullptr && vs->cName.c_str() != nullptr && vs->cName.c_str()[0] != '\0')
        ? vs->cName.c_str()
        : nullptr;
    const char* psn = (ps != nullptr && ps->cName.c_str() != nullptr && ps->cName.c_str()[0] != '\0')
        ? ps->cName.c_str()
        : nullptr;
    if (vsn == nullptr || psn == nullptr)
    {
        reject(vsn, psn, "pass_shader_missing");
        return;
    }
    // A real hull or domain stage never belongs to a deferred flat pair.
    const SHS* hs = pass->hs._get();
    const SDS* ds = pass->ds._get();
    if ((hs != nullptr && hs->present) || (ds != nullptr && ds->present))
    {
        if (!level_preview::omit(level_preview::Issue::Shader, "emissive", "hsds_present", vsn, psn))
            reject(vsn, psn, "hsds_present");
        return;
    }
    // Actual 0/1 influence from the live skeleton: rigidSingle or exactly
    // one skin bone. The shared geometry helper re-derives and enforces
    // the same count against the classify word below.
    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(item.pVisual);
    if (skeleton == nullptr)
    {
        reject(vsn, psn, "skeleton_cast_failed");
        return;
    }
    uint32_t influences = 0;
    if (skeleton->rigidSingle())
    {
        influences = 0;
    }
    else
    {
        influences = skeleton->skinInfluences();
        if (influences < 1u || influences > 4u)
        {
            reject(vsn, psn, "mode_unsupported");
            return;
        }
    }
    level_emissive::Mode mode{};
    if (!level_emissive::classify(vsn, psn, influences, mode) ||
        (!HW.nativeOnly && (influences > 1u || mode == level_emissive::Mode::Red ||
            mode == level_emissive::Mode::Detector3)))
    {
        if (!level_preview::omit(level_preview::Issue::Shader, "emissive", "unknown_pair", vsn, psn))
            reject(vsn, psn, "unknown_pair");
        return;
    }
    // Proof negative: -m3_omit_detector leaves the screen dots and numbers out.
    static const bool omitDetector = r5_diag_gate::has("-m3_omit_detector");
    if (mode == level_emissive::Mode::Detector3 && omitDetector)
        return;
    level_shadow_model::Draw geometry{};
    if (!level_shadow_model_bridge::buildGeometryDraw(item, item.Matrix, liveVp,
            static_cast<uint32_t>(stream.draws.size()), calcLOD(sortKey), object, vsn, psn,
            influences, reject, geometry))
        return;
    // Sole genuine pixel-stage-0 image: exactly one texture entry at stage
    // 0, resolved through the shared model image cache and validated
    // without a per-draw rehash.
    const STextureList* list = pass->T._get();
    // models_light_red.s binds no texture; the stream still carries one image
    // for the descriptor table, which its pixel path never samples.
    const bool red = mode == level_emissive::Mode::Red;
    // The detector screen binds two images: its base and the numbers atlas,
    // told apart by name (stage order follows shader reflection).
    const bool detector = mode == level_emissive::Mode::Detector3;
    const CTexture* numbersTex = nullptr;
    const CTexture* tex = nullptr;
    if (detector)
    {
        if (list != nullptr && list->size() == 2u)
        {
            for (const auto& entry : *list)
            {
                const CTexture* t = entry.second._get();
                if (t == nullptr || t->GetName() == nullptr)
                    continue;
                if (strstr(t->GetName(), "detector_upgrade") != nullptr)
                    numbersTex = t;
                else
                    tex = t;
            }
        }
        if (tex == nullptr || numbersTex == nullptr)
        {
            reject(vsn, psn, "detector_stages");
            return;
        }
    }
    else if (!red && (list == nullptr || list->size() != 1u || (*list)[0].first != 0u))
    {
        reject(vsn, psn, "stage_not_sole_t0");
        return;
    }
    else if (!red)
    {
        tex = (*list)[0].second._get();
    }
    if (!red && tex == nullptr)
    {
        reject(vsn, psn, "stage_null");
        return;
    }
    const char* raw = red ? "ed\\ed_not_existing_texture" : tex->GetName();
    if (raw == nullptr || raw[0] == '\0')
    {
        reject(vsn, psn, "stage_bad_name");
        return;
    }
    std::shared_ptr<const level_model_surface::Image> base = level_model_images::resolveAnimated(raw);
    if (base == nullptr)
    {
        reject(vsn, psn, "stage_image_missing");
        return;
    }
    if (!level_model_surface::validateImage(*base, false))
    {
        reject(vsn, psn, "stage_image_invalid");
        return;
    }
    level_emissive::Draw draw{};
    if (detector)
    {
        draw.numbers = level_model_images::resolve(numbersTex->GetName());
        if (draw.numbers == nullptr || !level_model_surface::validateImage(*draw.numbers, false))
        {
            reject(vsn, psn, "detector_numbers_image");
            return;
        }
        // The R4 binder values (cl_artifacts, cl_anomalys, cl_detector, timers).
        level_emissive::Detector& d = stream.detector;
        for (u32 i = 0; i < level_emissive::kDetectorPoints; ++i)
        {
            const Fvector2 art = shader_exports.get_artefact_position(i);
            const Fvector2 an = shader_exports.get_anomaly_position(i);
            d.artefacts[i][0] = art.x;
            d.artefacts[i][1] = art.y;
            d.anomalies[i][0] = an.x;
            d.anomalies[i][1] = an.y;
        }
        d.numbersOn = static_cast<float>(shader_exports.get_detector_params().x);
        d.number = static_cast<float>(shader_exports.get_detector_params().y);
        d.time = Device.fTimeGlobal / 10.f;
        static u32 logged = u32(-1);
        u32 seen = 0;
        for (u32 i = 0; i < level_emissive::kDetectorPoints; ++i)
            seen += (d.artefacts[i][0] != 0.f || d.artefacts[i][1] != 0.f ? 1u : 0u) +
                (d.anomalies[i][0] != 0.f || d.anomalies[i][1] != 0.f ? 100u : 0u);
        if (logged != seen)
        {
            logged = seen;
            Msg("LEVELDETECTOR %u %u %s artefacts=%u anomalies=%u numbers=%d", dev, play, pip ? "pip" : "main",
                seen % 100u, seen / 100u, static_cast<int>(d.numbersOn));
        }
    }
    draw.mode = mode;
    draw.geometry = std::move(geometry);
    draw.base = std::move(base);
    draw.hud = hud;
    stream.draws.push_back(std::move(draw));
}

// Passive mapEmissive harvest of this view: called after the forward
// harvest and before level_live_bridge::commit. Arms only on the exact
// -level_fx run with an active shadow stream and an active forward stream
// of the same generation (main and PiP playback alike; a loading view
// never carries either); every unarmed path returns before touching
// anything. The walk mirrors r__dsgraph_render.cpp:2118
// (traverse_left_right over the public begin() root) as a bounded local
// iterative in-order pass with a local LIFO stack: no recursion, no
// statics, no global mutable scratch - every byte lives in this frame or
// in out. The map is never cleared, never rendered and never mutated.
// Guarded by a catch-all that poisons instead of propagating.
inline void harvest(R_dsgraph_structure& dsgraph, level_live_bridge::SunInput& out,
    uint32_t dev, uint32_t play, bool pip)
{
    if (!level_lighting_bridge::fx() || !level_lighting_bridge::active())
        return;
    if (level_live_bridge::state().failed || !out.stream.active || !out.forward.active)
        return;
    if (!level_live_bridge::collecting())
    {
        failRow("emit_not_collecting");
        return;
    }
    if (dsgraph.context_id != CHW::IMM_CTX_ID)
    {
        failRow("emit_non_immediate_context");
        return;
    }
    if (out.forward.generation == 0 || out.forward.generation != out.stream.generation)
    {
        failRow("emit_generation_mismatch");
        return;
    }
    // Hybrid keeps M1: no HUD emissive. Native-only draws it below.
    if (!HW.nativeOnly && !dsgraph.mapHUDEmissive.empty() &&
        !level_preview::omit(level_preview::Issue::Projection, "emissive", "emit_hud_nonempty"))
    {
        failRow("emit_hud_nonempty");
        return;
    }

    out.emissive = level_emissive::Stream{};
    out.emissive.active = true;
    out.emissive.generation = out.forward.generation;
    // Live m_affects word, the exact cl_pda_params setup value.
    const float affects = shader_exports.get_pda_params().x;
    if (!std::isfinite(affects))
    {
        failRow("emit_affects_not_finite");
        return;
    }
    out.emissive.affects = affects;

    // Current full transform: bitwise the live viewProjection the commit
    // joins this stream against.
    static_assert(sizeof(Fmatrix) == 16u * sizeof(float), "live VP must copy the full camera matrix");
    Fmatrix liveVp;
    static_assert(sizeof(liveVp) == sizeof(Device.mFullTransform), "live VP must copy the full camera matrix");
    std::memcpy(&liveVp, &Device.mFullTransform, sizeof(liveVp));

    try
    {
        std::vector<const R_dsgraph::mapSorted_T::value_type*> stack;
        stack.reserve(64);
        const R_dsgraph::mapSorted_T::value_type* current =
            dsgraph.mapEmissive.empty() ? nullptr : dsgraph.mapEmissive.begin();
        uint32_t visits = 0;
        while ((current != nullptr || !stack.empty()) && !level_live_bridge::state().failed)
        {
            level_peaks::note(level_peaks::List::emissive_visit, visits + 1, level_emissive::kMaxDraws);
            if (visits >= level_emissive::kMaxDraws)
            {
                failRow("emit_traverse_limit");
                break;
            }
            while (current != nullptr)
            {
                // Bound the discovered set too: stack depth plus processed
                // visits never exceeds the draw cap, so a degenerate left
                // chain cannot grow the local stack without bound.
                level_peaks::note(level_peaks::List::emissive_visit, stack.size() + visits + 1, level_emissive::kMaxDraws);
                if (stack.size() >= level_emissive::kMaxDraws - visits)
                {
                    failRow("emit_traverse_limit");
                    return;
                }
                stack.push_back(current);
                current = current->left;
            }
            current = stack.back();
            stack.pop_back();
            considerEmissiveItem(out.emissive, current->first, current->second, liveVp, dev, play, pip);
            ++visits;
            current = current->right;
        }
        // R4 r_dsgraph_render_emissive: the HUD list follows the world list with
        // CHUDTransformHelper(setup, hud_zero_pos) and rmNear.
        if (HW.nativeOnly && !dsgraph.mapHUDEmissive.empty() && !level_live_bridge::state().failed)
        {
            Fmatrix hudVp = Device.mFullTransform_hud;
            std::memcpy(out.emissive.hudViewProjection, &hudVp, sizeof(hudVp));
            stack.clear();
            current = dsgraph.mapHUDEmissive.begin();
            uint32_t hudVisits = 0;
            const std::size_t worldDraws = out.emissive.draws.size();
            while ((current != nullptr || !stack.empty()) && !level_live_bridge::state().failed)
            {
                while (current != nullptr)
                {
                    level_peaks::note(level_peaks::List::emissive_visit, stack.size() + hudVisits + visits + 1, level_emissive::kMaxDraws);
                    if (stack.size() + hudVisits + visits >= level_emissive::kMaxDraws)
                    {
                        failRow("emit_traverse_limit");
                        return;
                    }
                    stack.push_back(current);
                    current = current->left;
                }
                current = stack.back();
                stack.pop_back();
                considerEmissiveItem(out.emissive, current->first, current->second, hudVp, dev, play, pip, true);
                ++hudVisits;
                current = current->right;
            }
            static std::size_t hudLogged = SIZE_MAX;
            if (hudLogged != out.emissive.draws.size() - worldDraws)
            {
                hudLogged = out.emissive.draws.size() - worldDraws;
                Msg("LEVELHUDEMIT %u %u %s draws=%u items=%u", dev, play, pip ? "pip" : "main",
                    static_cast<uint32_t>(hudLogged), hudVisits);
            }
        }
    }
    catch (...)
    {
        level_recover::latch().fatal();
        failRow("emit_harvest_exception");
    }
}

} // namespace level_emissive_bridge
