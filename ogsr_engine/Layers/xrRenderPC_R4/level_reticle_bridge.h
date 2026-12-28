#pragma once
// Live per-view 3DSS scope reticle draw export for DX12 composition.
// Included from R4 translation units after stdafx.h / r4.h (level_live_bridge.h).
// Strictly acyclic: never includes level_live_bridge.h.
//
// Reads the pre-consumption R4 sorted scope HUD map (mapScopeHUDSorted2 E[4],
// or mapScopeHUDSorted E[2] fallback) on the main view while Is3dssZoomed is
// true, strictly read-only (no clearing, no mutation, no D3D11 calls, no GPU
// readbacks, no borrowed GPU pointers). Transforms real RM_SINGLE CPU replica
// vertices through the exact portable mirror of 3dss_reticle.vs /
// 3dss_reticle.gs / 3dss_reticle_susat.gs (level_reticle.h), attaches owned
// immutable s_base texture identity/pixels via level_model_images::resolve,
// and publishes the validated stream into level_view::View::reticle.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../Include/level_reticle.h"
#include "../../Include/level_rigid.h"
#include "../../Include/level_view.h"
#include "../../xr_3da/xr_object.h" // CObject for readObjectId (acyclic; cannot include level_shadow_bridge.h)
#include "../../xr_3da/x_ray.h"
#include "../xrRender/FBasicVisual.h"
#include "../xrRender/FVisual.h"
#include "../xrRender/LightTrack.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "../../xr_3da/Environment.h"
#include "../xrRender/PipEyecup.h"
#include "../xrRender/ResourceManager.h"
#include "../xrRender/SkeletonX.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "../xrRender/xrRender_console.h"
#include "../xrRenderDX10/level_live_mode.h"
#include "level_model_images.h"
#include "level_skin_bridge.h" // packRow and fillPalette for skinned reticles

// Global definitions live in xrGame/Actor.cpp and xrGame/Weapon.cpp.
// Declared at global scope so references inside namespace level_reticle_bridge
// never bind to namespace-local extern symbols.
extern bool Is3dssZoomed;
extern float g_3dss_pip_res_scale_eff;
extern float g_3dss_pip_lens_scale_eff;
extern bool g_3dss_pip_optical;

namespace level_reticle_bridge {

struct State {
    bool activeHarvest = false; // re-entry guard
    bool hasLastFrame = false;
    uint32_t lastFrame = 0;
    uint32_t lastGeneration = 0;
    bool hasDiagGeneration = false;
    uint32_t diagGeneration = 0;
    std::vector<std::string> seenDiagKeys{};
};

inline constexpr std::size_t kMaxDiagEntriesPerGeneration = 64u;

inline State& state() {
    static State s;
    return s;
}

inline void resetGuards() {
    State& s = state();
    s.activeHarvest = false;
    s.hasLastFrame = false;
    s.lastFrame = 0;
    s.lastGeneration = 0;
    s.hasDiagGeneration = false;
    s.diagGeneration = 0;
    s.seenDiagKeys.clear();
}

inline void logDiagOnce(uint32_t generation,
                        uint32_t frame,
                        uint32_t play,
                        const char* action,
                        const char* reason,
                        const char* slot,
                        const char* model,
                        std::string_view vsName,
                        std::string_view gsName,
                        std::string_view psName,
                        std::string_view texName = {}) {
    State& st = state();
    if (!st.hasDiagGeneration || st.diagGeneration != generation) {
        st.hasDiagGeneration = true;
        st.diagGeneration = generation;
        st.seenDiagKeys.clear();
    }
    if (st.seenDiagKeys.size() >= kMaxDiagEntriesPerGeneration) {
        return;
    }
    std::string key;
    key.reserve(128);
    key.append(action ? action : "");
    key.push_back('|');
    key.append(reason ? reason : "");
    key.push_back('|');
    key.append(slot ? slot : "");
    key.push_back('|');
    key.append(vsName);
    key.push_back('|');
    key.append(gsName);
    key.push_back('|');
    key.append(psName);
    key.push_back('|');
    key.append(texName);
    if (std::find(st.seenDiagKeys.begin(), st.seenDiagKeys.end(), key) != st.seenDiagKeys.end()) {
        return;
    }
    st.seenDiagKeys.push_back(std::move(key));
    const std::string vsStr(vsName);
    const std::string gsStr(gsName);
    const std::string psStr(psName);
    const std::string texStr(texName);
    Msg("LEVELRETICLE %s gen=%u frame=%u play=%u slot=%s reason=%s model=%s vs=%s gs=%s ps=%s tex=%s",
        action ? action : "diag",
        generation, frame, play,
        slot ? slot : "unknown",
        reason ? reason : "unknown",
        (model && model[0]) ? model : "unknown",
        vsStr.empty() ? "none" : vsStr.c_str(),
        gsStr.empty() ? "none" : gsStr.c_str(),
        psStr.empty() ? "none" : psStr.c_str(),
        texStr.empty() ? "none" : texStr.c_str());
}

inline void onLevelLoad() {
    resetGuards();
}

inline void onLevelUnload() {
    resetGuards();
}

inline void onFailure() {
    resetGuards();
}

struct HarvestGuard {
    bool& flag;
    explicit HarvestGuard(bool& f) : flag(f) { flag = true; }
    ~HarvestGuard() { flag = false; }
    HarvestGuard(const HarvestGuard&) = delete;
    HarvestGuard& operator=(const HarvestGuard&) = delete;
};

inline level_reticle::Mat4 toMat4(const Fmatrix& m) {
    level_reticle::Mat4 out{};
    static_assert(sizeof(out.m) == sizeof(Fmatrix), "Mat4 size must match Fmatrix");
    std::memcpy(out.m, &m, sizeof(out.m));
    return out;
}

inline level_reticle::Vec4 toVec4(const Fvector4& v) {
    return level_reticle::Vec4{v.x, v.y, v.z, v.w};
}

// Mirrors r4.cpp cl_custom_export::setup, Blender_Recorder_StandartBinding.cpp
// binder_hud_params and binder_screen_params verbatim. No hardcoded GA constants.
inline level_reticle::ShaderExports readLiveShaderExports() {
    level_reticle::ShaderExports ex{};
    ex.param1 = toVec4(shader_exports.get_custom_params("s3ds_param_1"));
    ex.param2 = toVec4(shader_exports.get_custom_params("s3ds_param_2"));
    ex.param3 = toVec4(shader_exports.get_custom_params("s3ds_param_3"));
    ex.param4 = toVec4(shader_exports.get_custom_params("s3ds_param_4"));
    ex.markNumber = toVec4(shader_exports.get_custom_params("mark_number"));
    ex.markColor = toVec4(shader_exports.get_custom_params("mark_color"));
    ex.hudParams = toVec4(shader_exports.get_hud_params());
    ex.fov = Device.fFOV;
    ex.valid = level_reticle::isFiniteShaderExports(ex);
    return ex;
}

// Mirrors r4.cpp cl_custom_export::setup for s3ds_pip_params verbatim.
inline level_reticle::Vec4 readLivePipParams() {
    const float ls = (ps_r_3dss_pip && ps_r_3dss_pip_3d_body)
                         ? clampr(::g_3dss_pip_lens_scale_eff, 1.0f, 2.5f)
                         : 1.0f;
    return level_reticle::Vec4{
        (ps_r_3dss_pip && ps_r_3dss_pip_3d_body) ? 1.f : 0.f,
        ps_r_3dss_pip ? (::g_3dss_pip_optical ? 2.f : 1.f) : 0.f,
        ps_r_3dss_pip ? ::g_3dss_pip_res_scale_eff : 1.f,
        ls,
    };
}

// Same smart_cast<CObject*> + u16(-1) rule as level_shadow_bridge::detail::shadowObjectId
// and r__dsgraph_render.cpp gameplayObjectId (cannot include level_shadow_bridge.h:
// it includes level_live_bridge.h).
inline uint32_t readObjectId(IRenderable* renderable) noexcept {
    if (renderable == nullptr) return 0xFFFFFFFFu;
    const CObject* obj = smart_cast<CObject*>(renderable);
    if (obj == nullptr || obj->ID() == u16(-1)) return 0xFFFFFFFFu;
    return static_cast<uint32_t>(obj->ID());
}

// Resolves an exact named DX10 texture bound in SPass::constants + SPass::T.
// Uses existing immutable CPU image cache (level_model_images::resolve) and
// retains shared ownership via aliasing shared_ptr (zero copy, no GPU pointer).
inline bool resolveStageTexture(const SPass* pass,
                                const char* samplerName,
                                level_reticle::TextureIdentity& out,
                                std::string& rawNameOut,
                                std::string& err) {
    out = level_reticle::TextureIdentity{};
    rawNameOut.clear();
    if (!pass || !pass->constants._get() || !pass->T._get()) {
        err = "missing_constants_or_textures";
        return false;
    }
    const R_constant* c = pass->constants->get(samplerName)._get();
    if (!c) {
        err = std::string(samplerName) + "_constant_missing";
        return false;
    }
    if (c->destination != RC_dest_sampler || c->type != RC_dx10texture) {
        err = std::string(samplerName) + "_not_dx10_texture";
        return false;
    }
    const u32 stage = static_cast<u32>(c->samp.index);
    const STextureList& list = *pass->T;
    const CTexture* tex = nullptr;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].first == stage) {
            tex = list[i].second._get();
            break;
        }
    }
    if (!tex) {
        err = std::string(samplerName) + "_stage_unbound";
        return false;
    }
    const char* rawName = tex->GetName();
    if (!rawName || rawName[0] == '\0') {
        err = std::string(samplerName) + "_name_empty";
        return false;
    }
    rawNameOut = rawName;
    out.name = rawName;

    std::shared_ptr<const level_model_surface::Image> img = level_model_images::resolve(rawName);
    if (!img) {
        err = std::string(samplerName) + "_image_missing";
        return false;
    }
    if (!level_model_surface::validateImage(*img, false)) {
        err = std::string(samplerName) + "_image_invalid";
        return false;
    }
    out.name = img->name;
    out.hash = img->hash;
    out.width = img->width;
    out.height = img->height;
    out.mipCount = img->levels;
    out.format = static_cast<uint32_t>(img->format);
    out.byteSize = static_cast<uint32_t>(img->bytes.size());
    out.hasData = true;
    // Share ownership of the immutable cache entry's byte vector with zero copy.
    out.ownedPixels = std::shared_ptr<const std::vector<std::uint8_t>>(img, &img->bytes);
    return true;
}

inline bool resolveSBaseTexture(const SPass* pass,
                                level_reticle::TextureIdentity& out,
                                std::string& rawNameOut,
                                std::string& err) {
    return resolveStageTexture(pass, "s_base", out, rawNameOut, err);
}

inline bool resolveSInsideTexture(const SPass* pass,
                                  level_reticle::TextureIdentity& out,
                                  std::string& rawNameOut,
                                  std::string& err) {
    return resolveStageTexture(pass, "s_inside", out, rawNameOut, err);
}

inline void recordReject(level_reticle::Stream& stream,
                         level_reticle::RejectReason reason,
                         const char* detail) {
    ++stream.counts.rejected;
    stream.lastReject = reason;
    stream.lastRejectDetail = detail ? detail : "";
}

// The values R4's binders (Blender_Recorder_StandartBinding.cpp) give these constants.
inline level_reticle::R4Globals readR4Globals() {
    level_reticle::R4Globals g{};
    const CEnvDescriptorMixer& env = *g_pGamePersistent->Environment().CurrentEnv;
    const float t = Device.fTimeGlobal;
    g.timers = {t, t * 10.f, t / 10.f, _sin(t)};
    const float n = env.fog_near, f = env.fog_far, r = 1.f / (f - n);
    g.fogParams = {-n * r, n, f, r};
    g.fogColor = {env.fog_color.x, env.fog_color.y, env.fog_color.z, 0.f};
    g.ambient = {env.ambient.x, env.ambient.y, env.ambient.z, env.weight};
    g.hemiColor = {env.hemi_color.x, env.hemi_color.y, env.hemi_color.z, env.hemi_color.w};
    g.sunColor = {env.sun_color.x, env.sun_color.y, env.sun_color.z, 0.f};
    g.sunDir = {env.sun_dir.x, env.sun_dir.y, env.sun_dir.z, 0.f};
    g.eyePosition = {Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, 1.f};
    g.screenParams = {Device.fFOV, Device.fASPECT, tanf(deg2rad(Device.fFOV) / 2.f), env.far_plane * 0.75f};
    for (u32 i = 0; i < g.eyecup.size(); ++i)
        g.eyecup[i] = toVec4(PipEyecup_GetConstant(i));
    g.valid = true;
    return g;
}

// L_material as CRender::apply_object + CBackend::apply_lmaterial set it, and the
// pass textures beyond s_base and s_inside.
inline void readR4Draw(level_reticle::Draw& draw, const SPass* pass, IRenderable* renderable) {
    float hemi = 0.f, sun = 0.f;
    if (renderable && renderable->renderable_ROS()) {
        if (CROS_impl* light = smart_cast<CROS_impl*>(renderable->renderable_ROS())) {
            light->update_smooth(renderable);
            hemi = 0.75f * light->get_hemi();
            sun = 0.75f * light->get_sun();
        }
    }
    float material = 0.f;
    if (const R_constant* c = pass->constants->get("s_base")._get()) {
        const STextureList& list = *pass->T;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].first == static_cast<u32>(c->samp.index) && list[i].second._get())
                material = list[i].second->m_material;
        }
    }
    draw.lMaterial = {hemi, sun, 0.f, (material + .5f) / 4.f};
    for (const char* name : {"s_inside", "s_dirt", "s_heat_map", "s_bezel", "s_bezel_bump"}) {
        level_reticle::TextureIdentity texture{};
        std::string raw, error;
        if (resolveStageTexture(pass, name, texture, raw, error))
            draw.r4Textures.emplace_back(name, std::move(texture));
    }
}

inline void harvestItem(level_reticle::Stream& stream,
                        const R_dsgraph::mapSorted_T::value_type& node,
                        const level_reticle::Vec4& pipParams,
                        float eyecupCW,
                        float eyecupFitZ,
                        const Fmatrix& hudView,
                        const Fmatrix& hudProj,
                        const Fmatrix& hudFullTransform) {
    const float sortKey = node.first;
    const R_dsgraph::_MatrixItemS& item = node.second;

    if (!item.pVisual) {
        recordReject(stream, level_reticle::RejectReason::NullVisual, "null_visual");
        return;
    }
    if (!item.se) {
        recordReject(stream, level_reticle::RejectReason::NullShaderElement, "null_shader_element");
        return;
    }

    const shared_str dbgName = item.pVisual->getDebugName();
    const char* modelRaw = dbgName.c_str() ? dbgName.c_str() : "";

    // Identify the explicit ShaderElement slot inserted by r__dsgraph_build.cpp:
    //   mapScopeHUDSorted2 -> E[4] (reticle), optional E[0] (base) & E[1] (zwrite)
    //   mapScopeHUDSorted  -> E[2] (reticle), optional E[0] (base) & E[1] (zwrite)
    enum class ElementSlot {
        Unslotted,
        Base0,
        ZWrite1,
        ReticleExpected,
        Other,
    };
    const std::size_t expectedReticleSlot =
        stream.sourceMap == level_reticle::SourceMap::ScopeHudSorted2 ? 4u : 2u;
    const char* slotLabel = "unslotted";
    ElementSlot slot = ElementSlot::Unslotted;
    if (const Shader* visualShader = item.pVisual->shader._get()) {
        if (item.se == visualShader->E[0]._get()) {
            slot = ElementSlot::Base0;
            slotLabel = "E[0]";
        } else if (item.se == visualShader->E[1]._get()) {
            slot = ElementSlot::ZWrite1;
            slotLabel = "E[1]";
        } else if (item.se == visualShader->E[expectedReticleSlot]._get()) {
            slot = ElementSlot::ReticleExpected;
            slotLabel = expectedReticleSlot == 4u ? "E[4]" : "E[2]";
        } else {
            slot = ElementSlot::Other;
            slotLabel = "E[other]";
        }
    }

    if (item.se->passes.size() != 1u) {
        recordReject(stream, level_reticle::RejectReason::BadPassCount, "pass_count_not_1");
        logDiagOnce(stream.generation, stream.frame, stream.play,
                    "reject", "pass_count_not_1", slotLabel, modelRaw, {}, {}, {});
        return;
    }
    const SPass* pass = item.se->passes[0]._get();
    if (!pass || !pass->vs._get() || !pass->gs._get() || !pass->ps._get()) {
        if (slot == ElementSlot::Base0 || slot == ElementSlot::ZWrite1) {
            ++stream.counts.skippedNonReticle;
            logDiagOnce(stream.generation, stream.frame, stream.play,
                        "skip", "known_base_or_zwrite_missing_stage", slotLabel, modelRaw, {}, {}, {});
        } else {
            recordReject(stream, level_reticle::RejectReason::ShaderMismatch, "reticle_missing_shader_stage");
            logDiagOnce(stream.generation, stream.frame, stream.play,
                        "reject", "reticle_missing_shader_stage", slotLabel, modelRaw, {}, {}, {});
        }
        return;
    }
    const SHS* hs = pass->hs._get();
    const SDS* ds = pass->ds._get();

    const char* vsRaw = pass->vs->cName.c_str();
    const char* gsRaw = pass->gs->cName.c_str();
    const char* psRaw = pass->ps->cName.c_str();
    const std::string_view vsName = vsRaw ? std::string_view(vsRaw) : std::string_view{};
    const std::string_view gsName = gsRaw ? std::string_view(gsRaw) : std::string_view{};
    const std::string_view psName = psRaw ? std::string_view(psRaw) : std::string_view{};

    if ((hs && hs->present) || (ds && ds->present)) {
        recordReject(stream, level_reticle::RejectReason::ShaderMismatch, "unexpected_hs_ds");
        logDiagOnce(stream.generation, stream.frame, stream.play,
                    "reject", "unexpected_hs_ds", slotLabel, modelRaw, vsName, gsName, psName);
        return;
    }

    level_reticle::Variant gsVariant = level_reticle::Variant::Standard;
    level_reticle::PsVariant psVariant = level_reticle::PsVariant::Unknown;

    if (slot == ElementSlot::Base0 || slot == ElementSlot::ZWrite1) {
        if (level_reticle::isKnownBaseOrZwritePass(vsName, gsName, psName)) {
            ++stream.counts.skippedNonReticle;
            const char* skipReason = slot == ElementSlot::Base0 ? "known_base_e0" : "known_zwrite_e1";
            logDiagOnce(stream.generation, stream.frame, stream.play,
                        "skip", skipReason, slotLabel, modelRaw, vsName, gsName, psName);
            return;
        }
        recordReject(stream, level_reticle::RejectReason::ShaderMismatch, "unexpected_base_zwrite_shaders");
        logDiagOnce(stream.generation, stream.frame, stream.play,
                    "reject", "unexpected_base_zwrite_shaders", slotLabel, modelRaw, vsName, gsName, psName);
        return;
    }

    if (slot == ElementSlot::Other) {
        recordReject(stream, level_reticle::RejectReason::ShaderMismatch, "unexpected_element_slot");
        logDiagOnce(stream.generation, stream.frame, stream.play,
                    "reject", "unexpected_element_slot", slotLabel, modelRaw, vsName, gsName, psName);
        return;
    }

    if (slot == ElementSlot::Unslotted && level_reticle::isKnownBaseOrZwritePass(vsName, gsName, psName)) {
        ++stream.counts.skippedNonReticle;
        logDiagOnce(stream.generation, stream.frame, stream.play,
                    "skip", "known_base_or_zwrite_unslotted", slotLabel, modelRaw, vsName, gsName, psName);
        return;
    }

    if (!level_reticle::isReticlePass(vsName, gsName, psName, gsVariant, psVariant)) {
        recordReject(stream, level_reticle::RejectReason::ShaderMismatch, "reticle_shader_mismatch");
        logDiagOnce(stream.generation, stream.frame, stream.play,
                    "reject", "reticle_shader_mismatch", slotLabel, modelRaw, vsName, gsName, psName);
        return;
    }

    if (stream.draws.size() >= level_reticle::kMaxReticleDraws) {
        recordReject(stream, level_reticle::RejectReason::Overflow, "draw_limit");
        return;
    }

    // Geometry: CPU replicas of a rigid (RM_SINGLE) or skinned reticle.
    const u32 type = item.pVisual->Type;
    if (type != MT_SKELETON_GEOMDEF_ST && type != MT_SKELETON_GEOMDEF_PM) {
        recordReject(stream, level_reticle::RejectReason::UnsupportedSkinMode, "non_skeleton_visual");
        return;
    }
    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(item.pVisual);
    if (!skeleton) {
        recordReject(stream, level_reticle::RejectReason::UnsupportedSkinMode, "not_skeleton");
        return;
    }
    Fvisual* mesh = smart_cast<Fvisual*>(item.pVisual);
    if (!mesh || mesh->iBase != 0u) {
        recordReject(stream, level_reticle::RejectReason::ReplicaMismatch, "mesh_missing_or_nonzero_ibase");
        return;
    }
    if (type != MT_SKELETON_GEOMDEF_ST) {
        // PM progressive windowing for reticle meshes is not expected in R4; fail explicitly.
        recordReject(stream, level_reticle::RejectReason::UnsupportedSkinMode, "pm_reticle_unsupported");
        return;
    }

    const bool rigid = skeleton->rigidSingle();
    if (!rigid && !HW.nativeOnly) {
        recordReject(stream, level_reticle::RejectReason::UnsupportedSkinMode, "not_rigid_single");
        return;
    }
    ref_smem<vertBoned1W> vPin;
    ref_smem<u16> iPin;
    CSkeletonX::SSkinReplica replica;
    u32 vRows = 0, iRows = 0, influences = 0;
    const u16* indices = nullptr;
    if (rigid) {
        vPin = skeleton->retainRigidVertices1W();
        iPin = skeleton->retainRigidIndices();
        vRows = vPin.size();
        iRows = iPin.size();
        indices = *iPin;
        if (!*vPin) {
            recordReject(stream, level_reticle::RejectReason::ReplicaMismatch, "cpu_replica_mismatch");
            return;
        }
    } else {
        if (!skeleton->skinReplica(replica) || !replica.vertices || replica.influences < 1u || replica.influences > 4u) {
            recordReject(stream, level_reticle::RejectReason::ReplicaMismatch, "skin_replica_missing");
            return;
        }
        influences = replica.influences;
        vRows = replica.rows;
        iRows = replica.indexCount;
        indices = replica.index;
    }
    if (!indices || vRows == 0u || iRows < 3u || vRows != mesh->vCount || iRows != mesh->iCount) {
        recordReject(stream, level_reticle::RejectReason::ReplicaMismatch, "cpu_replica_mismatch");
        return;
    }
    if (!level_reticle::reticleVsMatches(vsName, influences)) {
        recordReject(stream, level_reticle::RejectReason::UnsupportedSkinMode, "vs_skin_mismatch");
        return;
    }
    if (mesh->dwPrimitives == 0u || mesh->dwPrimitives > (UINT32_MAX / 3u)) {
        recordReject(stream, level_reticle::RejectReason::BadGeometry, "bad_primitive_count");
        return;
    }
    const u32 indexCount = mesh->dwPrimitives * 3u;
    if (indexCount > iRows || indexCount > level_reticle::kMaxReticleVerticesPerDraw) {
        recordReject(stream, level_reticle::RejectReason::BadGeometry, "index_count_out_of_range");
        return;
    }

    CKinematics* parent = rigid ? skeleton->rigidParent() : skeleton->PipGetParent();
    const u32 bone = rigid ? skeleton->rigidBone() : 0u;
    if (!parent || bone >= parent->LL_BoneCount()) {
        recordReject(stream, level_reticle::RejectReason::ReplicaMismatch, "parent_or_bone_invalid");
        return;
    }
    std::vector<level_skin::Bone> palette;
    if (!rigid) {
        const u32 bones = skeleton->skinBones();
        if (bones == 0u || bones > level_skin_bridge::kMaxBones || bones > parent->LL_BoneCount() ||
            !level_skin_bridge::fillPalette(parent, bones, palette)) {
            recordReject(stream, level_reticle::RejectReason::NonFiniteTransform, "bad_palette");
            return;
        }
    }

    // Exact s_base material texture identity and owned immutable CPU pixels.
    level_reticle::TextureIdentity sBase{};
    std::string rawTexName;
    std::string texErr;
    if (!resolveSBaseTexture(pass, sBase, rawTexName, texErr)) {
        recordReject(stream, level_reticle::RejectReason::MissingTexture, texErr.c_str());
        logDiagOnce(stream.generation, stream.frame, stream.play,
                    "reject", texErr.c_str(), slotLabel, modelRaw, vsName, gsName, psName, rawTexName);
        return;
    }

    // Actual s_inside wall texture from SPass stage (no substitute on failure).
    level_reticle::TextureIdentity sInside{};
    std::string rawInsideName;
    std::string insideErr;
    if (!resolveSInsideTexture(pass, sInside, rawInsideName, insideErr)) {
        sInside = level_reticle::TextureIdentity{};
        logDiagOnce(stream.generation, stream.frame, stream.play,
                    "warn", insideErr.c_str(), slotLabel, modelRaw, vsName, gsName, psName, rawInsideName);
    }

    // Verify 3dss.s shader selection consistency (diagnostic evidence only; never overrides SPass).
    level_reticle::Variant expGs = level_reticle::Variant::Standard;
    level_reticle::PsVariant expPs = level_reticle::PsVariant::Generic;
    level_reticle::classifyShaderByTexture(rawTexName, expGs, expPs);
    if (expGs != gsVariant || expPs != psVariant) {
        Msg("LEVELRETICLE warn shader_tex_mismatch frame=%u tex=%s gs=%s(exp=%s) ps=%s(exp=%s)",
            stream.frame, rawTexName.c_str(),
            gsRaw ? gsRaw : "", level_reticle::expectedGsName(expGs),
            psRaw ? psRaw : "", level_reticle::expectedPsName(expPs));
    }

    // World / WV / WVP transforms matching 3dss_reticle.vs + X-Ray Fmatrix::mul order.
    // Skinned vertices are already in model space, so no bone matrix applies.
    Fmatrix worldF;
    if (rigid)
        worldF.mul_43(item.Matrix, parent->LL_GetTransform_R(static_cast<u16>(bone)));
    else
        worldF = item.Matrix;
    Fmatrix wvF;
    wvF.mul(hudView, worldF);
    Fmatrix wvpF;
    wvpF.mul(hudFullTransform, worldF);

    const level_reticle::Mat4 world = toMat4(worldF);
    const level_reticle::Mat4 view = toMat4(hudView);
    const level_reticle::Mat4 projection = toMat4(hudProj);
    const level_reticle::Mat4 wv = toMat4(wvF);
    const level_reticle::Mat4 wvp = toMat4(wvpF);
    if (!level_reticle::isFiniteMat4(world) || !level_reticle::isFiniteMat4(view) ||
        !level_reticle::isFiniteMat4(projection) || !level_reticle::isFiniteMat4(wv) ||
        !level_reticle::isFiniteMat4(wvp)) {
        recordReject(stream, level_reticle::RejectReason::NonFiniteTransform, "non_finite_matrix");
        return;
    }

    // Build pre-GS triangle list from the real CPU replica.
    std::vector<level_reticle::Vertex> inputVerts;
    inputVerts.reserve(indexCount);
    for (u32 idx = 0; idx < indexCount; ++idx) {
        const u16 vi = indices[idx];
        if (vi >= vRows) {
            recordReject(stream, level_reticle::RejectReason::BadGeometry, "index_out_of_bounds");
            return;
        }
        level_reticle::Vec3 P{}, N{}, T{}, B{};
        level_reticle::Vec2 tc{};
        // R4 draws from D3DCOLOR vertex data: normalized, truncated to a byte,
        // unpacked as 2*q/255-1. The truncation bias turns the lens tangent frame
        // by about .007, which shifts the scope image through V_tangent.
        const auto asR4 = [](const Fvector& v) {
            float n[3] = {v.x, v.y, v.z};
            level_skin_bridge::core::normalizeSafe(n);
            for (float& c : n)
                c = level_skin_bridge::core::decodeNormal(level_skin_bridge::core::quantizeNormal(c));
            return level_reticle::Vec3{n[0], n[1], n[2]};
        };
        const auto attributes = [&](const auto& src) {
            T = asR4(src.T);
            B = asR4(src.B);
            tc = {src.u, src.v};
        };
        if (rigid) {
            const vertBoned1W& src = (*vPin)[vi];
            P = {src.P.x, src.P.y, src.P.z};
            N = asR4(src.N);
            attributes(src);
        } else {
            switch (influences) {
            case 1: attributes(static_cast<const vertBoned1W*>(replica.vertices)[vi]); break;
            case 2: attributes(static_cast<const vertBoned2W*>(replica.vertices)[vi]); break;
            case 3: attributes(static_cast<const vertBoned3W*>(replica.vertices)[vi]); break;
            default: attributes(static_cast<const vertBoned4W*>(replica.vertices)[vi]); break;
            }
            level_skin::Vertex packed{};
            const char* error = nullptr;
            if (!level_skin_bridge::packRow(replica, vi, influences, packed, error) ||
                !level_reticle::skinReticleVertex(packed, palette.data(), palette.size(), P, N, T, B)) {
                recordReject(stream, level_reticle::RejectReason::BadGeometry, error ? error : "joint_out_of_range");
                return;
            }
        }
        const level_reticle::Vertex vtx =
            level_reticle::buildVertexFromRigid(P, N, T, B, tc, world, wv, wvp);
        if (!level_reticle::isFiniteVertex(vtx)) {
            recordReject(stream, level_reticle::RejectReason::BadGeometry, "non_finite_input_vertex");
            return;
        }
        inputVerts.push_back(vtx);
    }

    // Transform through the exact portable mirror of 3dss_reticle.gs / 3dss_reticle_susat.gs.
    level_reticle::Params params{};
    params.variant = gsVariant;
    params.pipParams = pipParams;
    params.eyecupCW = eyecupCW;
    params.eyecupFitZ = eyecupFitZ;

    std::vector<level_reticle::Vertex> outVerts;
    level_reticle::BatchStats batchStats{};
    std::string gsErr;
    if (!level_reticle::transformTriangles(
            inputVerts.data(), inputVerts.size(), params, outVerts, batchStats, gsErr)) {
        recordReject(stream, level_reticle::RejectReason::BadGeometry, gsErr.c_str());
        return;
    }

    level_reticle::Draw draw{};
    draw.ordinal = static_cast<uint32_t>(stream.draws.size());
    draw.sortKey = sortKey;
    draw.ssa = item.ssa;
    draw.object = readObjectId(item.pObject);
    draw.child = skeleton->rigidChild();
    draw.bone = bone;
    draw.influences = influences;
    draw.modelHash = modelRaw[0] ? level_rigid::modelHash(modelRaw) : 0u;
    draw.modelName = modelRaw;
    draw.vsName = std::string(vsName);
    draw.gsName = std::string(gsName);
    draw.psName = std::string(psName);
    draw.gsVariant = gsVariant;
    draw.psVariant = psVariant;
    if (HW.nativeOnly && IS_OGSR_GA && slot == ElementSlot::ReticleExpected) {
        const auto* shader = item.pVisual->shader._get();
        const auto* base = shader->E[0]._get();
        const auto* restore = shader->E[1]._get();
        // Check the elements on this visual. The sorted map may contain
        // unrelated lenses and may omit the duplicate E[0]/E[1] entries.
        const auto stages = [](const ShaderElement* element) -> level_reticle::HudDepthStages {
            if (!element || element->passes.size() != 1u)
                return {};
            const auto* depthPass = element->passes[0]._get();
            if (!depthPass || !depthPass->vs._get() || !depthPass->gs._get() || !depthPass->ps._get() ||
                (depthPass->hs._get() && depthPass->hs->present) ||
                (depthPass->ds._get() && depthPass->ds->present))
                return {};
            return {depthPass->vs->cName.c_str(), depthPass->gs->cName.c_str(), depthPass->ps->cName.c_str()};
        };
        draw.hasHudGlassDepthPair = base && base->flags.iScopeLense &&
            level_reticle::matchesHudGlassDepthPair(stages(base), stages(restore), influences);
    }
    draw.sBase = std::move(sBase);
    draw.sInside = std::move(sInside);
    draw.params = params;
    draw.world = world;
    draw.view = view;
    draw.projection = projection;
    draw.wv = wv;
    draw.wvp = wvp;
    draw.inputVertices = std::move(inputVerts);
    draw.vertices = std::move(outVerts);
    draw.stats = batchStats;
    if (stream.r4.valid && level_reticle::usesR4PixelShader(draw))
        readR4Draw(draw, pass, item.pObject);

    stream.counts.inputTriangles += static_cast<uint32_t>(draw.stats.inputTriangles);
    stream.counts.discardedTriangles += static_cast<uint32_t>(draw.stats.discarded);
    stream.counts.passedTriangles += static_cast<uint32_t>(draw.stats.passed);
    stream.counts.expandedTriangles += static_cast<uint32_t>(draw.stats.expanded);
    stream.counts.emittedVertices += static_cast<uint32_t>(draw.stats.emittedVertices);
    if (draw.sBase.hasData) {
        ++stream.counts.texturedDraws;
    }
    if (draw.sInside.hasData) {
        ++stream.counts.insideDraws;
    }
    stream.draws.push_back(std::move(draw));
    stream.counts.draws = static_cast<uint32_t>(stream.draws.size());
}

inline void logSummary(const level_reticle::Stream& s) {
    const char* src = s.sourceMap == level_reticle::SourceMap::ScopeHudSorted2
                          ? "mapScopeHUDSorted2"
                          : (s.sourceMap == level_reticle::SourceMap::ScopeHudSorted
                                 ? "mapScopeHUDSorted"
                                 : "none");
    const uint64_t digest = level_reticle::digestStream(s);
    Msg("LEVELRETICLE frame=%u play=%u gen=%u active=%d src=%s upscaled=%d "
        "visited=%u skipped=%u draws=%u rejected=%u in=%u disc=%u pass=%u exp=%u verts=%u "
        "inside=%u clamp=%d(%.4f,%.4f,%.4f,%.4f) pip=(%.3f,%.3f,%.3f,%.3f) ec=(%.3f,%.3f) "
        "reject=%s:%s digest=%016llx",
        s.frame, s.play, s.generation, s.active ? 1 : 0, src, s.upscaled ? 1 : 0,
        s.counts.visited, s.counts.skippedNonReticle, s.counts.draws, s.counts.rejected,
        s.counts.inputTriangles, s.counts.discardedTriangles, s.counts.passedTriangles,
        s.counts.expandedTriangles, s.counts.emittedVertices,
        s.counts.insideDraws,
        s.clampActive ? 1 : 0,
        s.clampRect.u0, s.clampRect.v0, s.clampRect.u1, s.clampRect.v1,
        s.pipParams.x, s.pipParams.y, s.pipParams.z, s.pipParams.w,
        s.eyecupCW, s.eyecupFitZ,
        level_reticle::rejectReasonName(s.lastReject),
        s.lastRejectDetail.empty() ? "ok" : s.lastRejectDetail.c_str(),
        static_cast<unsigned long long>(digest));
    if (s.exports.valid) {
        Msg("LEVELRETICLEEXP frame=%u p1=(%.3f,%.3f,%.3f,%.3f) p2=(%.3f,%.3f,%.3f,%.3f) "
            "p3=(%.3f,%.3f,%.3f,%.3f) p4=(%.3f,%.3f,%.3f,%.3f) "
            "mn=(%.3f,%.3f,%.3f,%.3f) mc=(%.3f,%.3f,%.3f,%.3f) hud=(%.3f,%.3f,%.3f,%.3f) fov=%.3f",
            s.frame,
            s.exports.param1.x, s.exports.param1.y, s.exports.param1.z, s.exports.param1.w,
            s.exports.param2.x, s.exports.param2.y, s.exports.param2.z, s.exports.param2.w,
            s.exports.param3.x, s.exports.param3.y, s.exports.param3.z, s.exports.param3.w,
            s.exports.param4.x, s.exports.param4.y, s.exports.param4.z, s.exports.param4.w,
            s.exports.markNumber.x, s.exports.markNumber.y, s.exports.markNumber.z, s.exports.markNumber.w,
            s.exports.markColor.x, s.exports.markColor.y, s.exports.markColor.z, s.exports.markColor.w,
            s.exports.hudParams.x, s.exports.hudParams.y, s.exports.hudParams.z, s.exports.hudParams.w,
            s.exports.fov);
    }
    for (const level_reticle::Draw& d : s.draws) {
        if (level_reticle::isValPsoPupilCandidate(d)) {
            const level_reticle::Vec4& p = s.eyecupPupil;
            Msg("LEVELRETICLEPSO frame=%u ord=%u pupil=(%.6f,%.6f,%.6f,%.6f) inputs_eligible=%d",
                s.frame, d.ordinal, p.x, p.y, p.z, p.w,
                level_reticle::isEligiblePsoPupilDraw(s, d) ? 1 : 0);
        }
        Msg("LEVELRETICLEDRAW frame=%u ord=%u model=%s child=%u bone=%u "
            "vs=%s gs=%s ps=%s tex=%s hash=%016llx %ux%u mips=%u bytes=%u "
            "inside=%s ih=%016llx %ux%u im=%u ib=%u "
            "in=%u disc=%u pass=%u exp=%u verts=%u",
            s.frame, d.ordinal,
            d.modelName.empty() ? "unknown" : d.modelName.c_str(),
            d.child, d.bone,
            d.vsName.c_str(), d.gsName.c_str(), d.psName.c_str(),
            d.sBase.name.empty() ? "none" : d.sBase.name.c_str(),
            static_cast<unsigned long long>(d.sBase.hash),
            d.sBase.width, d.sBase.height, d.sBase.mipCount, d.sBase.byteSize,
            d.sInside.name.empty() ? "none" : d.sInside.name.c_str(),
            static_cast<unsigned long long>(d.sInside.hash),
            d.sInside.width, d.sInside.height, d.sInside.mipCount, d.sInside.byteSize,
            static_cast<unsigned>(d.stats.inputTriangles),
            static_cast<unsigned>(d.stats.discarded),
            static_cast<unsigned>(d.stats.passed),
            static_cast<unsigned>(d.stats.expanded),
            static_cast<unsigned>(d.stats.emittedVertices));
    }
}

// Harvests pre-consumption sorted scope reticle draws into view.reticle on
// main views when zoomed. Leaves view.reticle inactive on PiP, legacy mode,
// unzoomed frames, empty maps, or on any validation failure.
inline void harvestMain(CRender& renderer, level_view::View& view, uint32_t generation) {
    view.reticle = level_reticle::Stream{};
    if (view.pip || r5::legacyN7Mode()) {
        return;
    }

    State& st = state();
    if (st.activeHarvest) {
        view.reticle.lastReject = level_reticle::RejectReason::Reentry;
        view.reticle.lastRejectDetail = "harvest_reentry";
        return;
    }
    HarvestGuard guard(st.activeHarvest);

    if (st.hasLastFrame && st.lastGeneration == generation && st.lastFrame == view.frame) {
        view.reticle.lastReject = level_reticle::RejectReason::FrameMismatch;
        view.reticle.lastRejectDetail = "duplicate_frame";
        return;
    }

    if (!::Is3dssZoomed) {
        return;
    }

    R_dsgraph_structure& dsgraph = renderer.get_imm_context();
    const bool useSorted2 = !dsgraph.mapScopeHUDSorted2.empty();
    const bool useSorted1 = !useSorted2 && !dsgraph.mapScopeHUDSorted.empty();
    if (!useSorted2 && !useSorted1) {
        return;
    }

    // Non-const ref only because xr_fixed_map::begin() has no const overload;
    // traversal below keeps a const node pointer and never mutates or clears the map.
    R_dsgraph::mapSorted_T& map =
        useSorted2 ? dsgraph.mapScopeHUDSorted2 : dsgraph.mapScopeHUDSorted;

    level_reticle::Stream stream{};
    stream.frame = view.frame;
    stream.play = view.play;
    stream.generation = generation;
    stream.sourceMap = useSorted2
                           ? level_reticle::SourceMap::ScopeHudSorted2
                           : level_reticle::SourceMap::ScopeHudSorted;
    stream.upscaled = useSorted2;
    stream.pipWidth = view.width;
    stream.pipHeight = view.height;
    stream.pipParams = readLivePipParams();
    stream.exports = readLiveShaderExports();
    if (HW.nativeOnly)
        stream.r4 = readR4Globals();

    const Fvector4 ecC = PipEyecup_GetConstant(PEC_C);
    const Fvector4 ecT = PipEyecup_GetConstant(PEC_T);
    stream.eyecupCW = ecC.w;
    stream.eyecupFitZ = ecT.z;
    stream.eyecupPupil = toVec4(PipEyecup_GetConstant(PEC_P));

    const level_reticle::ClampRect rawClamp{
        g_pip_lens_clamp_rect_rt.x,
        g_pip_lens_clamp_rect_rt.y,
        g_pip_lens_clamp_rect_rt.z,
        g_pip_lens_clamp_rect_rt.w,
    };
    if (level_reticle::validClampRect(rawClamp)) {
        stream.clampActive = true;
        stream.clampRect = rawClamp;
    } else {
        stream.clampActive = false;
        stream.clampRect = level_reticle::inactiveClampRect();
    }

    try {
        // Strictly read-only reverse in-order walk (right, node, left), matching
        // R_dsgraph_structure::r_dsgraph_render_scope_sorted back-to-front order.
        std::vector<const R_dsgraph::mapSorted_T::value_type*> stack;
        stack.reserve(32);
        const R_dsgraph::mapSorted_T::value_type* current = map.empty() ? nullptr : map.begin();
        while (current != nullptr || !stack.empty()) {
            if (stream.counts.visited >= level_reticle::kMaxReticleVisits) {
                recordReject(stream, level_reticle::RejectReason::Overflow, "visit_limit");
                break;
            }
            while (current != nullptr) {
                stack.push_back(current);
                current = current->right;
            }
            current = stack.back();
            stack.pop_back();
            ++stream.counts.visited;
            harvestItem(stream, *current, stream.pipParams, stream.eyecupCW, stream.eyecupFitZ,
                        Device.mView_hud, Device.mProject_hud, Device.mFullTransform_hud);
            current = current->left;
        }
    } catch (...) {
        recordReject(stream, level_reticle::RejectReason::BadGeometry, "harvest_exception");
    }

    st.hasLastFrame = true;
    st.lastFrame = view.frame;
    st.lastGeneration = generation;

    level_reticle::publishStream(stream, HW.nativeOnly);

    logSummary(stream);
    view.reticle = std::move(stream);
}

} // namespace level_reticle_bridge
