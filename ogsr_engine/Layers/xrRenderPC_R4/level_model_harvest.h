#pragma once
// N7 M1 deferred-only animated model harvest (D). SkeletonX-dependent binding
// builder. Included ONLY by ogsr_engine/Layers/xrRender/r__dsgraph_render.cpp
// after stdafx.h / r4.h and the bridge headers; never by any bridge header,
// so the renderer-side producer stays acyclic from r4_R_render.cpp.
//
// buildBinding turns one accepted animated draw - the actual priority-0
// pass-0 SPass, the visual's CSkeletonX and the item's live CROS_impl - into
// one validated level_model_surface::Binding, or a model_* fail token (with
// a LEVELMODELPASS row in strict mode or an N7OMIT at the interactive
// rollback site). tessLod/tessProjection are the caller's
// harvest-time capture for the PN modes: the actual calcLOD word of the
// accepted draw and a row-major copy of the live projection it renders with
// (world Device.mProject, hands Device.mProject_hud, never a combined VP);
// both are copied only onto PN bindings, everything else keeps both zero.
// Read-only inspection of live resources only:
// the real PS cName, the compiled HS/DS sh words, the pixel-stage texture
// list, the CPU vertex replicas and the hemi cube are read, nothing is
// loaded, bound, uploaded or waited on, and no D3D11 call is made. Single
// render thread.
// Model harvest by Muse Spark (Meta, T3 Code); alphaRef harvest and PN
// words by GLM 5.3 Flash (Z.ai, T3 Code); the rigid HUD equipment gate
// by GLM 5.3 Flash (Z.ai, T3 Code).

#include "../../Include/level_gloss.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/SkeletonX.h"
#include "../xrRender/xrRender_console.h"
#include "level_model_bridge.h"
#include "level_preview_bridge.h"

namespace level_model_harvest {

inline const char* logFail(const char* psName, const char* token) {
    // The interactive caller logs the omission after it has verified
    // and removed the unpaired geometry. Avoid a second row every frame.
    if (level_interactive::enabled())
        return token;
    Msg("LEVELMODELPASS %u %.120s %s", Device.dwFrame, psName != nullptr ? psName : "<noname>",
        token != nullptr ? token : "unknown");
    return token;
}

// Sanitized copy of one full original CPU replica: UV must be finite or the
// whole draw fails; a tangent/bitangent row with any nonfinite component or a
// squared length below 1e-12 is repaired by zeroing BOTH vectors for that row
// (UV and every other row preserved), counted in repaired, with the nonfinite
// subset counted separately in nonfinite.
template <typename V>
bool gatherRows(const V* src, uint32_t rows, std::vector<level_model_bridge::Vertex>& out,
    uint32_t& repaired, uint32_t& nonfinite, const char*& error) {
    error = nullptr;
    out.clear();
    out.resize(rows);
    repaired = 0;
    nonfinite = 0;
    for (uint32_t i = 0; i < rows; ++i) {
        const float u = src[i].u;
        const float v = src[i].v;
        if (!std::isfinite(u) || !std::isfinite(v)) {
            error = "model_uv_not_finite";
            return false;
        }
        const float tx = src[i].T.x;
        const float ty = src[i].T.y;
        const float tz = src[i].T.z;
        const float bx = src[i].B.x;
        const float by = src[i].B.y;
        const float bz = src[i].B.z;
        const bool finiteTB = std::isfinite(tx) && std::isfinite(ty) && std::isfinite(tz) &&
            std::isfinite(bx) && std::isfinite(by) && std::isfinite(bz);
        const float tLen2 = tx * tx + ty * ty + tz * tz;
        const float bLen2 = bx * bx + by * by + bz * bz;
        level_model_bridge::Vertex& dst = out[i];
        dst.uv[0] = u;
        dst.uv[1] = v;
        if (!finiteTB || tLen2 < 1e-12f || bLen2 < 1e-12f) {
            dst.tangent[0] = 0.f;
            dst.tangent[1] = 0.f;
            dst.tangent[2] = 0.f;
            dst.binormal[0] = 0.f;
            dst.binormal[1] = 0.f;
            dst.binormal[2] = 0.f;
            ++repaired;
            if (!finiteTB)
                ++nonfinite;
        } else {
            dst.tangent[0] = tx;
            dst.tangent[1] = ty;
            dst.tangent[2] = tz;
            dst.binormal[0] = bx;
            dst.binormal[1] = by;
            dst.binormal[2] = bz;
        }
    }
    return true;
}

// Opaque replica pins: the bridge cache keeps these alive without ever
// naming the SkeletonX types, so a cached Geometry can never outlive - or
// alias the address of - a freed replica block.
struct RigidPin {
    ref_smem<vertBoned1W> hold;
};

struct SkinPin {
    CSkeletonX::SSkinReplica replica;
};

// Interactive world pass isolation by GPT-6.3 Astra (Codex). Decide before
// either geometry stream appends a draw. Missing PS objects and malformed
// supported bindings still follow the normal validation path.
inline bool classifyPass(SPass* pass, const char* name, bool hands, level_model_surface::Mode& mode) {
    const SHS* hs = pass->hs._get();
    const SDS* ds = pass->ds._get();
    // The elite detector and computer screens are native-only; hybrid keeps refusing them.
    if (!HW.nativeOnly && name && (std::strcmp(name, "models_detector_3_base") == 0 ||
            std::strcmp(name, "models_compscreen") == 0))
        return false;
    return level_model_surface::classify(name, hands, hs && hs->present, ds && ds->present, mode);
}

inline bool worldLensDepthPass(SPass* pass, const char* ps) {
    if (!HW.nativeOnly || !ps || std::strcmp(ps, "3dss_base") != 0 ||
        !pass->vs._get() || !pass->gs._get())
        return false;
    const auto vs = pass->vs->cName.c_str();
    const auto gs = pass->gs->cName.c_str();
    return vs && gs && level_model_surface::worldLensDepth(vs, gs, ps,
        (pass->hs._get() && pass->hs->present) || (pass->ds._get() && pass->ds->present));
}

inline bool skipUnsupportedWorldPass(SPass* pass) {
    if (!level_interactive::enabled() || !pass)
        return false;
    const SPS* ps = pass->ps._get();
    const char* name = ps ? ps->cName.c_str() : nullptr;
    level_model_surface::Mode mode{};
    if (!name || !*name || classifyPass(pass, name, false, mode) || worldLensDepthPass(pass, name))
        return false;
    return level_preview::omit(level_preview::Issue::Shader, "model", "model_ps_unsupported", nullptr, name);
}

enum class DrawLane { Default, RigidWorld, Equipment };

// Builds one binding for an accepted draw. hands marks the first-person
// pairing (Hud/HudPN only); replicaRows is the accepted draw's own full
// replica row count (never a PM window count). tessLod/tessProjection are
// the caller's harvest capture described above; tessProjection must be 16
// row-major floats whenever a PN mode can reach this call, and is read only
// for PN modes. Null return means success;
// any other return is the model_* token, already logged bounded.
inline const char* buildBinding(SPass* pass, CSkeletonX* skeleton, CROS_impl* ros, bool hands,
    uint32_t replicaRows, float tessLod, const float* tessProjection,
    level_model_surface::Binding& out, DrawLane lane = DrawLane::Default, IRenderable* owner = nullptr) {
    if (pass == nullptr)
        return logFail(nullptr, "model_pass_missing");
    const SPS* ps = pass->ps._get();
    const char* psName = (ps != nullptr && ps->cName.c_str() != nullptr) ? ps->cName.c_str() : nullptr;
    if (psName == nullptr || *psName == '\0')
        return logFail(nullptr, "model_ps_missing");
    level_model_surface::Mode mode{};
    // The equipment validator already checked the complete shader pair,
    // influence count and absence of tessellation. World admission is unchanged.
    if (lane == DrawLane::Equipment && HW.nativeOnly && std::strcmp(psName, "particle_hard") == 0)
        mode = level_model_surface::Mode::HudParticleHard;
    else if (lane == DrawLane::Equipment && HW.nativeOnly && std::strcmp(psName, "particle_alphaonly") == 0)
        mode = level_model_surface::Mode::HudParticleAlpha;
    else if (lane == DrawLane::RigidWorld && !hands && worldLensDepthPass(pass, psName))
        mode = level_model_surface::Mode::WorldLensDepth;
    else if (!classifyPass(pass, psName, hands, mode))
        return logFail(psName, "model_ps_unsupported");
    const uint32_t stages = level_model_surface::stageCount(mode);
    if (stages == 0u || stages > 6u)
        return logFail(psName, "model_stage_count");
    STextureList* list = pass->T._get();
    if (list == nullptr)
        return logFail(psName, "model_texture_list_missing");
    const bool hud = mode == level_model_surface::Mode::Hud || mode == level_model_surface::Mode::HudPN;
    const CTexture* found[6] = {};
    bool seen[6] = {};
    for (const auto& entry : *list) {
        const uint32_t stage = entry.first;
        if (stage >= 256u)
            continue; // non-pixel sampler stage, never a surface slot
        if (hud && stage == 2u)
            continue; // dry HUD t2 is rain: present but never used
        // HUD equipment blenders also bind s_hud_rain; its slot varies by shader.
        if (std::strncmp(psName, "deffer_base_hud", 15) == 0 && entry.second._get() != nullptr &&
            std::strcmp(entry.second->cName.c_str(), "fx\\hud_rain") == 0)
            continue;
        if (stage >= stages)
            return logFail(psName, "model_stage_extraneous");
        if (seen[stage])
            return logFail(psName, "model_stage_duplicate");
        seen[stage] = true;
        const CTexture* tex = entry.second._get();
        if (tex == nullptr)
            return logFail(psName, "model_stage_null");
        found[stage] = tex;
    }
    for (uint32_t s = 0; s < stages; ++s) {
        if (!seen[s] || found[s] == nullptr)
            return logFail(psName, "model_stage_missing");
    }
    level_model_surface::Binding binding{};
    binding.mode = mode;
    for (uint32_t s = 0; s < stages; ++s) {
        binding.images[s] = level_model_images::resolveAnimated(found[s]->GetName());
        if (!binding.images[s])
            return logFail(psName, "model_image_missing");
    }
    const CTexture* base = found[0];
    if (HW.nativeOnly && owner && !level_model_surface::hudParticle(mode))
        binding.setParticleHeat(base->m_is_hot, owner->GetHotness(), owner->GetTransparency());
    if (level_model_surface::hudParticle(mode)) {
        if (!owner)
            return logFail(psName, "equipment_particle_owner_missing");
        binding.setParticleHeat(base->m_is_hot, owner->GetHotness(), owner->GetTransparency());
    }
    binding.material = (base->m_material + 0.5f) / 4.f;
    if (mode == level_model_surface::Mode::ColorClassic || mode == level_model_surface::Mode::DetailClassic ||
        mode == level_model_surface::Mode::DetailPN || mode == level_model_surface::Mode::FlatDetail)
        binding.scale = base->m_detail_scale;
    if (mode == level_model_surface::Mode::Classic ||
        mode == level_model_surface::Mode::ColorClassic || mode == level_model_surface::Mode::DetailClassic)
        binding.parallax = ps_r2_df_parallax_h;
    if (mode == level_model_surface::Mode::ScreenFlat) {
        const float affects = shader_exports.get_pda_params().x;
        binding.scale = Device.fTimeGlobal / 10.f;
        binding.parallax = affects * affects * 30.f;
    }
    // Aref cutout threshold: the live console global exactly as
    // binder_taa_jitter publishes it in m_taa_jitter.w; never derived from
    // a texture and never a hardcoded profile value.
    if (mode == level_model_surface::Mode::Aref || mode == level_model_surface::Mode::ArefFoliage ||
        mode == level_model_surface::Mode::HudAref)
        binding.alphaRef = level_gloss::alphaRef(ps_r_alphatest_threshold);
    if (mode == level_model_surface::Mode::ArefFoliage) {
        if (!g_pGamePersistent)
            return logFail(psName, "model_environment_missing");
        binding.material = 0.15f; // MAT_FLORA
        binding.wetness = g_pGamePersistent->Environment().wetness_factor;
        binding.foliageGloss = ps_ssfx_florafixes_1.z +
            (ps_ssfx_florafixes_1.w - ps_ssfx_florafixes_1.z) * binding.wetness;
    }
    // PN tessellation words, exclusively on the PN modes: the harvest lod
    // word and the row-major projection copied exactly as captured at this
    // accepted draw. A PN draw without a projection pointer fails loudly;
    // every other mode leaves both words zero.
    if (level_model_surface::isPN(mode)) {
        if (tessProjection == nullptr)
            return logFail(psName, "model_pn_projection_missing");
        binding.tessLod = tessLod;
        std::memcpy(binding.tessProjection, tessProjection, sizeof(binding.tessProjection));
    }
    if (ros == nullptr)
        return logFail(psName, "model_ros_missing");
    const float* hemi = ros->get_hemi_cube();
    if (hemi == nullptr)
        return logFail(psName, "model_hemi_missing");
    binding.positive[0] = hemi[CROS_impl::CUBE_FACE_POS_X];
    binding.positive[1] = hemi[CROS_impl::CUBE_FACE_POS_Y];
    binding.positive[2] = hemi[CROS_impl::CUBE_FACE_POS_Z];
    binding.negative[0] = hemi[CROS_impl::CUBE_FACE_NEG_X];
    binding.negative[1] = hemi[CROS_impl::CUBE_FACE_NEG_Y];
    binding.negative[2] = hemi[CROS_impl::CUBE_FACE_NEG_Z];
    if (skeleton == nullptr)
        return logFail(psName, "model_skeleton_missing");

    // Identity before allocation: the exact source block, influence count and
    // full replica row count are known without touching a vertex. A cache hit
    // reuses the resident entry with no gather, no pin and no replica rescan;
    // only a miss checks the budgets, sanitizes the replica once and moves it
    // into the cache.
    const char* error = nullptr;
    const void* vertexBlock = nullptr;
    uint32_t influences = 0;
    uint32_t rows = 0;
    ref_smem<vertBoned1W> rigidHold;
    CSkeletonX::SSkinReplica skinHold{};
    // N7 M4 primary HUD equipment (B): rigid single parts reach this harvest
    // through the HUD equipment stream too, so the gate is the skeleton's own
    // render mode; every world caller keeps its exact previous pairing.
    const bool rigid = skeleton->rigidSingle();
    if (rigid) {
        // Single-bone rigid part: the whole 1W block, retained by handle.
        rigidHold = skeleton->retainRigidVertices1W();
        rows = rigidHold.size();
        if (*rigidHold == nullptr || rows == 0u)
            return logFail(psName, "model_replica_missing");
        influences = 1u;
        vertexBlock = rigidHold._get();
    } else {
        if (!skeleton->skinReplica(skinHold))
            return logFail(psName, "model_replica_missing");
        rows = skinHold.rows;
        if (skinHold.vertices == nullptr || rows == 0u)
            return logFail(psName, "model_replica_missing");
        influences = skinHold.influences;
        if (influences < 1u || influences > 4u)
            return logFail(psName, "model_influence_count");
        vertexBlock = skinHold.vertexBlock;
    }
    if (rows != replicaRows)
        return logFail(psName, "model_replica_mismatch");
    std::shared_ptr<const level_model_bridge::Geometry> geometry =
        level_model_bridge::findGeometry(vertexBlock, influences, rows);
    if (!geometry) {
        if (!level_model_bridge::checkGeometryBudget(rows, error))
            return logFail(psName, error);
        std::vector<level_model_bridge::Vertex> verts;
        uint32_t repaired = 0;
        uint32_t nonfinite = 0;
        if (rigid) {
            if (!gatherRows(*rigidHold, rows, verts, repaired, nonfinite, error))
                return logFail(psName, error);
        } else {
            switch (influences) {
            case 1:
                if (!gatherRows(static_cast<const vertBoned1W*>(skinHold.vertices), rows, verts,
                        repaired, nonfinite, error))
                    return logFail(psName, error);
                break;
            case 2:
                if (!gatherRows(static_cast<const vertBoned2W*>(skinHold.vertices), rows, verts,
                        repaired, nonfinite, error))
                    return logFail(psName, error);
                break;
            case 3:
                if (!gatherRows(static_cast<const vertBoned3W*>(skinHold.vertices), rows, verts,
                        repaired, nonfinite, error))
                    return logFail(psName, error);
                break;
            default:
                if (!gatherRows(static_cast<const vertBoned4W*>(skinHold.vertices), rows, verts,
                        repaired, nonfinite, error))
                    return logFail(psName, error);
                break;
            }
        }
        std::shared_ptr<const void> pin;
        if (rigid) {
            RigidPin* raw = new RigidPin();
            raw->hold = rigidHold;
            pin = std::shared_ptr<const void>(
                raw, [](const void* p) { delete static_cast<const RigidPin*>(p); });
        } else {
            SkinPin* raw = new SkinPin();
            raw->replica = skinHold;
            pin = std::shared_ptr<const void>(
                raw, [](const void* p) { delete static_cast<const SkinPin*>(p); });
        }
        geometry = level_model_bridge::publishGeometry(vertexBlock, influences, rows,
            std::move(verts), repaired, nonfinite, std::move(pin), error);
        if (!geometry)
            return logFail(psName, error != nullptr ? error : "model_geometry_invalid");
    }
    binding.geometry = std::move(geometry);
    // Per-draw validation without rehash: the image mip hashes were verified at
    // resolve/publication time and the geometry hash at publishGeometry on the
    // cache miss, so a per-draw FNV over every mip chain is never repeated.
    if (!level_model_surface::validateBinding(binding, hands, replicaRows, false))
        return logFail(psName, "model_binding_invalid");
    if (mode == level_model_surface::Mode::ArefFoliage) {
        static bool reported = false; // immediate render thread only
        if (!reported) {
            Msg("N7MODEL %u %.120s bound", Device.dwFrame, psName);
            reported = true;
        }
    }
    out = std::move(binding);
    return nullptr;
}

} // namespace level_model_harvest
