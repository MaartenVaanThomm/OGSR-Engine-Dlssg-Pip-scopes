#pragma once
// Interactive draw isolation by GPT-6.3 Astra (Codex). Strict diagnostics
// below describe replay. Draw-local rejection precedes the only append.
// N7 M4 transparent CPU producer (D). Included from R4 translation units after
// stdafx.h / r4.h only: by r4_R_render.cpp right after the emissive harvest;
// the live bridge end-includes this header for the normal-table clear on
// failure and level load/unload. Never include from a backend header.
//
// Scope: on the exact -level_fx arm (accepted only on top of -level_sun, see
// level_lighting_bridge.h) the same playback view that carries the active
// emissive stream also carries a passive level transparent stream. Main and
// PiP alike; a loading preplay view never arms the sun consume and therefore
// never enters here. Without the switch nothing in this file runs and no
// unarmed mode, byte, draw order or validator changes.
//
// The harvest runs synchronously on the render thread in the immediate
// context, after the emissive harvest and before level_live_bridge::commit:
// this view's immediate mapSorted and mapDistort are walked in their real
// render order exactly like the native passes see them - but strictly
// read-only. The maps are never cleared, never rendered and never mutated.
// mapSorted is walked descending (right-left from the public begin() root,
// the true back-to-front order) with calcLOD and distance2 both taken from
// the real tree key (never item.ssa); mapDistort is walked pass then item
// order with calcLOD(item.ssa) and distance2 exactly 0. Every visited entry
// consumes one list ordinal, including skipped particles, reserved scope and
// proven-zero PDA screens; only MT_PARTICLE_EFFECT visuals and exact
// classified Scope in the distortion list (reserved for N8) are skipped,
// and the exact models_pda_screen pair is skipped only with a proven
// zero-alpha, zero depth/stencil-write proof (one LEVELZPDA row per skip,
// see level_pda_visibility.h). The interactive preview also leaves an
// ordinal gap for the pretransformed screen pair. Unknowns fail closed. PDA is
// never Scope and never a draw. The walks mirror
// level_particle_bridge.h as bounded local
// iterative passes (a local LIFO stack, no recursion, no global or static
// mutable scratch beyond the shared identity caches) and are guarded by a
// catch-all that poisons instead of propagating. Visits are bounded by
// level_transparent::kMaxDraws; neither list ever grows past it.
//
// Per sorted entry: the single pass of the item's own ShaderElement (an item
// with any other pass count fails closed), no active hull or domain stage,
// and the VS/PS pair classified by the portable level_transparent::classify
// over the actual 0/1 skeleton influence (rigidSingle or 1-bone skin; anything
// else fails closed) or the zero-influence static level path of Lightmap.
// Model families (Planes, Environment, Diffuse, Collimator on sorted; Glass
// on distort only) reuse level_shadow_model_bridge::buildGeometryDraw with
// the item's real world matrix, the real lod word, the actual R4 gameplay
// object id (the same shadowObjectId rule) and the current
// Device.mFullTransform as the WVP matrix (bitwise the live viewProjection
// the commit joins against). The stage-0 base image resolves through the
// shared level_model_images cache with validateImage(*base, false) - no
// per-draw rehash; Environment takes its stage-1 cube through the shared
// level_reflection_images cache with level_reflection::validate(*cube,
// false). Environment and Diffuse mirror the real apply_object CPU work:
// renderable_ROS() (lazy creation when allowed), update_smooth(owner) on
// the main pass only, then the real pROS words 0.75*get_hemi()/
// 0.75*get_sun(); every other family carries exact zero. The stream carries
// the live
// shader_exports.get_pda_params().x word (the m_affects binder value), the
// same word the emissive stream carries. Lightmap carries no model payload:
// the wallmark proof (live binding, catalog entry, live visual identity,
// null owner, identity transform) plus level_wallmark::select with the outer
// ordinal/visual/distance2/lod, t0 as the level base image, t1 as the hemi
// image and t2 as the lightmap image (each resolved through the shared gloss
// loader name map with no append) and t3 exactly $user$env_s0. The only
// CPU work beyond passive reads is the apply_object-mirror update_smooth on
// accepted sorted Environment/Diffuse draws on the main pass; no GPU call
// and no other state mutation occur here. Every failure emits
// one bounded LEVELTRANSREJECT row plus the run poison through
// level_live_bridge::fail; nothing throws out of the harvest.
//
// Normals: one immutable full-VB normal table per accepted model draw, the
// retained raw replica normal.xyz rows in mesh vertex order with the portable
// FNV-1a hash, validated once with level_transparent::validateNormals(...,
// true) at build; the identity cache is keyed by the owned mesh shared_ptr
// (at most 4096 entries across 256 MiB) and cleared alongside the reflection
// cube cache on failure and at level load/unload. Sampled views log one
// LEVELTRANS row after their LEVEL_EMIT_DRAW rows (dev, play, main|pip, the
// sorted and distort counts and the raw affects bits as lowercase hex8)
// followed by one LEVELTRANSDRAW row per draw in list order (dev, play, view,
// phase 2|3, ordinal, family, type, influences, child-or-visual, firstIndex,
// indexCount, vertices, the raw lod bits as lowercase hex8, the
// mesh/normal/base/cube hashes as lowercase hex16 with 0 when absent, and the
// raw hemi/sun bits as lowercase hex8). No paths appear in any row.
//
// Transparent producer by Muse Spark 1.3 (Meta, T3 Code).

#include "level_scope_lens.h"
#include "../../xr_3da/xr_object.h" // section name of a skipped distortion object
#include <unordered_set>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../Include/level_pda_visibility.h"
#include "../../Include/level_transparent.h"
#include "../xrRender/FBasicVisual.h"
#include "../xrRender/FVisual.h"
#include "../xrRender/LightTrack.h"
#include "../xrRender/r__dsgraph_structure.h"
#include "../xrRenderDX10/dx10StateUtils.h"
#include "level_gloss_loader.h"
#include "level_lighting_bridge.h"
#include "level_preview_bridge.h"
#include "level_live_bridge.h"
#include "level_model_images.h"
#include "level_reflection_images.h"
#include "level_shadow_bridge.h"
#include "level_shadow_model_bridge.h"

namespace level_transparent_bridge
{

// Frozen per-slice caps: normal-table entries and aggregate normal bytes.
constexpr uint32_t kMaxNormals = 4096u;
constexpr uint64_t kMaxNormalBytes = 256ull * 1024ull * 1024ull;

// Replica-block retainer for one cache entry: the live bridge owns the
// entry map with a type-erased pin, while the actual pins stay here with the
// harvest code that acquires them.
struct PinHold
{
    level_shadow_model_bridge::Pin pin; // retains both replica blocks for the entry lifetime
};

// One precise LEVELTRANS error row, then the run-wide poison through the
// live bridge, exactly like the emissive producer's failure shape.
inline void failRow(const char* token)
{
    Msg("LEVELTRANS error %s", token ? token : "unknown");
    level_live_bridge::fail("transparent_harvest_failed");
}

namespace detail
{

inline const char* vsName(const SPass* pass) noexcept
{
    const SVS* vs = (pass != nullptr) ? pass->vs._get() : nullptr;
    const char* raw = (vs != nullptr) ? vs->cName.c_str() : nullptr;
    return (raw != nullptr && raw[0] != '\0') ? raw : nullptr;
}

inline const char* psName(const SPass* pass) noexcept
{
    const SPS* ps = (pass != nullptr) ? pass->ps._get() : nullptr;
    const char* raw = (ps != nullptr) ? ps->cName.c_str() : nullptr;
    return (raw != nullptr && raw[0] != '\0') ? raw : nullptr;
}

// Exact identity test of one static transform, value comparison on the
// sixteen named members: no layout assumption, no tolerance, like the
// wallmark bridge's own test.
inline bool isIdentityMatrix(const Fmatrix& m)
{
    return m._11 == 1.0f && m._12 == 0.0f && m._13 == 0.0f && m._14 == 0.0f &&
        m._21 == 0.0f && m._22 == 1.0f && m._23 == 0.0f && m._24 == 0.0f &&
        m._31 == 0.0f && m._32 == 0.0f && m._33 == 1.0f && m._34 == 0.0f &&
        m._41 == 0.0f && m._42 == 0.0f && m._43 == 0.0f && m._44 == 1.0f;
}

// Actual 0/1 skeleton influence of one transparent visual, derived exactly
// like the emissive path: rigidSingle or 1..4 skin bones, anything else fails
// closed. Non-skeleton visuals (the static level Lightmap path) carry zero
// influences.
template <typename Reject>
inline bool influenceOf(dxRender_Visual* visual, const char* vsn, const char* psn,
    uint32_t& influences, Reject&& reject)
{
    const uint32_t type = static_cast<uint32_t>(visual->Type);
    if (type != static_cast<uint32_t>(MT_SKELETON_GEOMDEF_PM) &&
        type != static_cast<uint32_t>(MT_SKELETON_GEOMDEF_ST))
    {
        influences = 0;
        return true;
    }
    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(visual);
    if (skeleton == nullptr)
        return reject(vsn, psn, "skeleton_cast_failed");
    if (skeleton->rigidSingle())
    {
        influences = 0;
        return true;
    }
    influences = skeleton->skinInfluences();
    if (influences < 1u || influences > 4u)
        return reject(vsn, psn, "mode_unsupported");
    return true;
}

// One immutable full-VB normal table for an accepted model draw, cached by
// the owned mesh. Rows are the raw replica normal.xyz words in mesh vertex
// order; the hash is the portable FNV-1a over the contiguous rows and the
// table is validated once with inspect=true at build. A cache hit reuses the
// validated table without rehashing.
template <typename Reject>
inline bool normalsFor(const std::shared_ptr<const level_shadow_model::Mesh>& mesh,
    CSkeletonX* skeleton, uint32_t influences,
    std::shared_ptr<const level_transparent::Normals>& out, Reject&& reject)
{
    if (!mesh)
        return reject(nullptr, nullptr, "mesh_missing");
    if (skeleton == nullptr)
        return reject(nullptr, nullptr, "skeleton_cast_failed");
    const uint32_t rows = static_cast<uint32_t>(mesh->vb.size());
    if (rows == 0u || rows > level_model_surface::maxVertices)
        return reject(nullptr, nullptr, "normal_row_range");
    const auto found = normalState().normals.find(NormalKey{mesh});
    if (found != normalState().normals.end())
    {
        if (!found->second.normals ||
            !level_transparent::validateNormals(*found->second.normals, rows, false))
            return reject(nullptr, nullptr, "normal_cache_invalid");
        out = found->second.normals;
        return true;
    }
    if (normalState().normals.size() >= kMaxNormals)
        return reject(nullptr, nullptr, "normal_table_limit");
    const uint64_t bytes = static_cast<uint64_t>(rows) * sizeof(level_transparent::Normal);
    if (normalState().bytes + bytes > kMaxNormalBytes)
        return reject(nullptr, nullptr, "normal_table_bytes");
    level_shadow_model_bridge::Pin pin;
    const void* source = nullptr;
    if (influences == 0u)
    {
        pin.rigidVertices = skeleton->retainRigidVertices1W();
        if (*pin.rigidVertices == nullptr || pin.rigidVertices.size() != rows)
            return reject(nullptr, nullptr, "normal_replica_mismatch");
        source = *pin.rigidVertices;
    }
    else
    {
        if (!skeleton->skinReplica(pin.skin))
            return reject(nullptr, nullptr, "normal_replica_missing");
        if (pin.skin.influences != influences || pin.skin.rows != rows || pin.skin.vertices == nullptr)
            return reject(nullptr, nullptr, "normal_replica_mismatch");
        source = pin.skin.vertices;
    }
    auto built = std::make_shared<level_transparent::Normals>();
    built->rows.resize(rows);
    switch (influences)
    {
    case 0u:
    case 1u:
    {
        const vertBoned1W* typed = static_cast<const vertBoned1W*>(source);
        for (uint32_t r = 0; r < rows; ++r)
        {
            built->rows[r].xyz[0] = typed[r].N.x;
            built->rows[r].xyz[1] = typed[r].N.y;
            built->rows[r].xyz[2] = typed[r].N.z;
        }
        break;
    }
    case 2u:
    {
        const vertBoned2W* typed = static_cast<const vertBoned2W*>(source);
        for (uint32_t r = 0; r < rows; ++r)
        {
            built->rows[r].xyz[0] = typed[r].N.x;
            built->rows[r].xyz[1] = typed[r].N.y;
            built->rows[r].xyz[2] = typed[r].N.z;
        }
        break;
    }
    case 3u:
    {
        const vertBoned3W* typed = static_cast<const vertBoned3W*>(source);
        for (uint32_t r = 0; r < rows; ++r)
        {
            built->rows[r].xyz[0] = typed[r].N.x;
            built->rows[r].xyz[1] = typed[r].N.y;
            built->rows[r].xyz[2] = typed[r].N.z;
        }
        break;
    }
    case 4u:
    {
        const vertBoned4W* typed = static_cast<const vertBoned4W*>(source);
        for (uint32_t r = 0; r < rows; ++r)
        {
            built->rows[r].xyz[0] = typed[r].N.x;
            built->rows[r].xyz[1] = typed[r].N.y;
            built->rows[r].xyz[2] = typed[r].N.z;
        }
        break;
    }
    default:
        return reject(nullptr, nullptr, "mode_unsupported");
    }
    static_assert(sizeof(level_transparent::Normal) == 12, "normal row must stay 12 bytes");
    built->hash = level_model_surface::hashBytes(built->rows.data(), static_cast<size_t>(bytes));
    if (!level_transparent::validateNormals(*built, rows, true))
        return reject(nullptr, nullptr, "normal_table_invalid");
    auto hold = std::make_shared<PinHold>();
    hold->pin = std::move(pin);
    NormalEntry entry;
    entry.normals = built;
    entry.pin = std::move(hold);
    normalState().normals.emplace(NormalKey{mesh}, std::move(entry));
    normalState().bytes += bytes;
    out = built;
    return true;
}

inline std::uint32_t pdaFloatBits(float v) noexcept
{
    std::uint32_t w = 0;
    std::memcpy(&w, &v, sizeof(w));
    return w;
}

inline level_pda_visibility::BlendArg pdaBlendArg(D3D_BLEND v) noexcept
{
    switch (v)
    {
    case D3D_BLEND_ZERO: return level_pda_visibility::BlendArg::kZero;
    case D3D_BLEND_ONE: return level_pda_visibility::BlendArg::kOne;
    case D3D_BLEND_SRC_ALPHA: return level_pda_visibility::BlendArg::kSrcAlpha;
    case D3D_BLEND_INV_SRC_ALPHA: return level_pda_visibility::BlendArg::kInvSrcAlpha;
    default: break;
    }
    return level_pda_visibility::BlendArg::kOther;
}

inline level_pda_visibility::BlendOp pdaBlendOp(D3D_BLEND_OP v) noexcept
{
    return (v == D3D_BLEND_OP_ADD) ? level_pda_visibility::BlendOp::kAdd
                                   : level_pda_visibility::BlendOp::kOther;
}

// True when the live stencil words can mutate the target: enabled with a
// nonzero write mask and any fail/depth-fail/pass op other than KEEP.
inline bool pdaStencilMutates(const D3D_DEPTH_STENCIL_DESC& d) noexcept
{
    if (!d.StencilEnable || d.StencilWriteMask == 0)
        return false;
    return d.FrontFace.StencilFailOp != D3D_STENCIL_OP_KEEP ||
        d.FrontFace.StencilDepthFailOp != D3D_STENCIL_OP_KEEP ||
        d.FrontFace.StencilPassOp != D3D_STENCIL_OP_KEEP ||
        d.BackFace.StencilFailOp != D3D_STENCIL_OP_KEEP ||
        d.BackFace.StencilDepthFailOp != D3D_STENCIL_OP_KEEP ||
        d.BackFace.StencilPassOp != D3D_STENCIL_OP_KEEP;
}

// Proven-zero PDA screen skip shared by both walks. Returns true when vs/ps
// is the PDA pair and the draw was handled: a LEVELZPDA row on proof (the
// ordinal stays consumed, nothing joins the stream), or one bounded
// LEVELTRANSREJECT row with the live words, list and pass state fields plus
// the run poison when the screen is active or any permutation is wrong.
// Returns false for any other pair so the caller keeps the classify path.
// PDA is never Scope and never a model draw.
inline bool trySkipPda(const SPass* pass, dxRender_Visual* visual, const char* vsn,
    const char* psn, std::uint32_t influences, std::uint32_t objectId, std::uint32_t ordinal,
    std::uint32_t dev, std::uint32_t play, bool pip, std::uint32_t phase,
    const char* list)
{
    using namespace level_pda_visibility;
    if (!isPdaPair(vsn != nullptr ? std::string_view(vsn) : std::string_view{},
            psn != nullptr ? std::string_view(psn) : std::string_view{}))
        return false;
    // Explicit rigid proof: a zero influence count alone is not enough
    // because influenceOf yields 0 for ANY non-skeleton visual. Only an
    // MT_SKELETON_GEOMDEF_ST/PM visual with rigidSingle() set counts;
    // anything else keeps false and records the diagnostic below.
    Skeleton skeleton = Skeleton::kOther;
    if (visual != nullptr)
    {
        const std::uint32_t type = static_cast<std::uint32_t>(visual->Type);
        if (type == static_cast<std::uint32_t>(MT_SKELETON_GEOMDEF_PM) ||
            type == static_cast<std::uint32_t>(MT_SKELETON_GEOMDEF_ST))
        {
            const CSkeletonX* sk = dynamic_cast<const CSkeletonX*>(visual);
            if (sk != nullptr && sk->rigidSingle())
                skeleton = Skeleton::kRigidSingle;
        }
    }
    const Fvector& pda = shader_exports.get_pda_params();
    const float vision = shader_exports.get_pda_screen_vision();
    const Params params{pda.x, pda.y, pda.z, vision, ps_ssfx_hud_drops_1.y};
    D3D_BLEND_DESC blend{};
    D3D_DEPTH_STENCIL_DESC depth{};
    dx10StateUtils::ResetDescription(blend);
    dx10StateUtils::ResetDescription(depth);
    const bool stateMissing = (pass == nullptr || pass->state._get() == nullptr);
    if (!stateMissing)
    {
        pass->state->state_code.UpdateDesc(blend);
        pass->state->state_code.UpdateDesc(depth);
    }
    const auto& rt = blend.RenderTarget[0];
    const BlendProof proof{
        rt.BlendEnable != 0,
        pdaBlendArg(rt.SrcBlend),
        pdaBlendArg(rt.DestBlend),
        pdaBlendOp(rt.BlendOp),
        pdaBlendArg(rt.SrcBlendAlpha),
        pdaBlendArg(rt.DestBlendAlpha),
        pdaBlendOp(rt.BlendOpAlpha),
        blend.AlphaToCoverageEnable != 0,
        static_cast<std::uint8_t>(rt.RenderTargetWriteMask),
    };
    const DepthProof depthProof{
        depth.DepthWriteMask == D3D_DEPTH_WRITE_MASK_ZERO,
        pdaStencilMutates(depth),
    };
    Reason reason = Reason::kNotPdaPair;
    if (!stateMissing &&
        provenZero(std::string_view(vsn), std::string_view(psn), skeleton, influences, false,
            params, proof, depthProof, reason))
    {
        Msg("LEVELZPDA %u %u %s %u %u %08x %08x %08x %08x %08x", dev, play,
            pip ? "pip" : "main", phase, ordinal, pdaFloatBits(params.pdaX),
            pdaFloatBits(params.pdaY), pdaFloatBits(params.vision),
            pdaFloatBits(params.pdaZ), pdaFloatBits(params.dropsY));
        return true;
    }
    if (stateMissing)
        reason = Reason::kRgbBlend;
    if (level_preview::omit(level_preview::Issue::DrawInput, list ? list : "transparent", "pda_unsupported", vsn, psn))
        return true;
    Msg("LEVELTRANSREJECT %u %u %s %.64s %.64s %u pda_%s %s x=%08x y=%08x v=%08x w=%08x dy=%08x b=%u,%u,%u,%u,%u,%u m=%02x d=%u,%u,%u s=%u",
        dev, play, pip ? "pip" : "main", vsn != nullptr ? vsn : "null",
        psn != nullptr ? psn : "null", objectId,
        stateMissing ? "state_missing" : reasonName(reason), list != nullptr ? list : "unknown",
        pdaFloatBits(params.pdaX), pdaFloatBits(params.pdaY), pdaFloatBits(params.vision),
        pdaFloatBits(params.pdaZ), pdaFloatBits(params.dropsY),
        static_cast<unsigned>(proof.src), static_cast<unsigned>(proof.dst),
        static_cast<unsigned>(proof.op), static_cast<unsigned>(proof.srcAlpha),
        static_cast<unsigned>(proof.dstAlpha), static_cast<unsigned>(proof.opAlpha),
        static_cast<unsigned>(proof.writeMask), depth.DepthEnable ? 1u : 0u,
        static_cast<unsigned>(depth.DepthFunc), depth.DepthWriteMask == D3D_DEPTH_WRITE_MASK_ZERO ? 0u : 1u,
        depthProof.stencilMutates ? 1u : 0u);
    level_live_bridge::fail("transparent_harvest_failed");
    return true;
}

// Proven-zero pre-transformed pass on world geometry: the vertex shader needs
// POSITIONT and the mesh declaration has none, so R4's CreateInputLayout fails
// and it binds a null layout; its draw writes nothing. Level geometry with the
// screen-set blender (stub_notransform_t) is the known case.
inline bool r4LayoutImpossible(const SPass* pass, dxRender_Visual* visual)
{
    const SVS* vs = pass != nullptr ? pass->vs._get() : nullptr;
    const SInputSignature* input = vs != nullptr ? vs->signature._get() : nullptr;
    const Fvisual* mesh = dynamic_cast<const Fvisual*>(visual);
    if (input == nullptr || input->signature == nullptr || mesh == nullptr ||
        !mesh->rm_geom || !mesh->rm_geom->dcl)
        return false;
    const std::string_view blob(static_cast<const char*>(input->signature->GetBufferPointer()),
        input->signature->GetBufferSize());
    if (blob.find("POSITIONT") == std::string_view::npos)
        return false;
    for (const D3DVERTEXELEMENT9& element : mesh->rm_geom->dcl->dcl_code)
        if (element.Stream != 0xFF && element.Usage == D3DDECLUSAGE_POSITIONT)
            return false;
    return true;
}

} // namespace detail

inline std::uint32_t passBlendState(const SPass* pass)
{
    if (!pass || !pass->state._get())
        return 0;
    D3D_BLEND_DESC blend;
    D3D_DEPTH_STENCIL_DESC depth;
    dx10StateUtils::ResetDescription(blend);
    dx10StateUtils::ResetDescription(depth);
    pass->state->state_code.UpdateDesc(blend);
    pass->state->state_code.UpdateDesc(depth);
    const auto& rt = blend.RenderTarget[0];
    if (blend.AlphaToCoverageEnable || !depth.DepthEnable || depth.DepthFunc != D3D_COMPARISON_LESS_EQUAL)
        return 0;
    return level_transparent::passState(rt.BlendEnable != 0, rt.BlendOp == D3D_BLEND_OP_ADD, rt.SrcBlend,
        rt.DestBlend, depth.DepthWriteMask != D3D_DEPTH_WRITE_MASK_ZERO);
}

// Interactive only, after an unknown pair was omitted: distortion materials are
// N8 (named gap), so each object is named once by its section (render thread
// only, bounded). Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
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

// One accepted model draw on either list. Geometry reuses
// level_shadow_model_bridge::buildGeometryDraw with the item's real world
// matrix and the live viewProjection; the stage-0 base image resolves
// through the shared model image cache and the Environment stage-1 cube
// through the shared reflection cache, both validated without a per-draw
// rehash. Environment and Diffuse mirror the real apply_object CPU work
// (renderable_ROS() lazy creation, update_smooth(owner) on the main pass
// only, then the real pROS words 0.75*get_hemi()/0.75*get_sun()). The item
// template
// covers both _MatrixItemS (sorted) and _MatrixItem (distort): same leading
// fields, no inheritance.
template <typename Item, typename Reject>
inline bool considerModelDraw(level_transparent::Draw& draw, const Item& item, const SPass* pass,
    const Fmatrix& liveVp, uint32_t ordinal, float lod, float distance2,
    level_transparent::Family family, uint32_t influences,
    const char* vsn, const char* psn, bool mainPass, Reject&& reject)
{
    const uint32_t object = level_shadow_bridge::detail::shadowObjectId(item.pObject);
    level_shadow_model::Draw geometry{};
    if (!level_shadow_model_bridge::buildGeometryDraw(item, item.Matrix, liveVp, ordinal, lod,
            object, vsn, psn, influences, reject, geometry))
        return false;
    const STextureList* list = pass->T._get();
    const bool wantCube = (family == level_transparent::Family::Environment);
    if (list == nullptr || list->size() != (wantCube ? 2u : 1u))
        return reject(vsn, psn, "stage_count_invalid");
    const CTexture* stages[2] = {};
    for (const auto& entry : *list)
    {
        if (entry.first >= 2u || (entry.first == 1u && !wantCube))
            return reject(vsn, psn, "stage_unexpected");
        if (stages[entry.first] != nullptr)
            return reject(vsn, psn, "stage_duplicate");
        stages[entry.first] = entry.second._get();
        if (stages[entry.first] == nullptr)
            return reject(vsn, psn, "stage_null");
    }
    if (stages[0] == nullptr || (wantCube && stages[1] == nullptr))
        return reject(vsn, psn, "stage_missing");
    const char* baseName = stages[0]->cName.c_str();
    if (baseName == nullptr || baseName[0] == '\0')
        return reject(vsn, psn, "stage_bad_name");
    std::shared_ptr<const level_model_surface::Image> base = level_model_images::resolve(baseName);
    if (base == nullptr)
        return reject(vsn, psn, "stage_image_missing");
    if (!level_model_surface::validateImage(*base, false))
        return reject(vsn, psn, "stage_image_invalid");
    std::shared_ptr<const level_reflection::Cube> cube;
    if (wantCube)
    {
        const char* cubeName = stages[1]->cName.c_str();
        if (cubeName == nullptr || cubeName[0] == '\0')
            return reject(vsn, psn, "stage_bad_name");
        cube = level_reflection_images::resolve(cubeName);
        if (cube == nullptr)
            return reject(vsn, psn, "stage_cube_missing");
        if (!level_reflection::validate(*cube, false))
            return reject(vsn, psn, "stage_cube_invalid");
    }
    float hemi = 0.f;
    float sun = 0.f;
    if (family == level_transparent::Family::Environment || family == level_transparent::Family::Diffuse)
    {
        IRenderable* owner = item.pObject;
        if (owner == nullptr)
            return reject(vsn, psn, "ros_owner_missing");
        // Mirror R4 render_item::apply_object (r__dsgraph_render.cpp:1109,
        // r4.h:237-259): renderable_ROS() performs the lazy creation when
        // allowed (IRenderable.cpp:24), then update_smooth(owner) runs on
        // the main pass only; 0.75*get_hemi()/0.75*get_sun() unchanged.
        // update_smooth is itself once/device-frame guarded (LightTrack.cpp).
        IRender_ObjectSpecific* ros = owner->renderable_ROS();
        if (ros == nullptr)
            return reject(vsn, psn, owner->renderable.pROS_Allowed ? "ros_missing" : "ros_forbidden");
        CROS_impl* track = smart_cast<CROS_impl*>(ros);
        if (track == nullptr)
            return reject(vsn, psn, "ros_type");
        if (mainPass)
            track->update_smooth(owner);
        hemi = 0.75f * track->get_hemi();
        sun = 0.75f * track->get_sun();
        if (!std::isfinite(hemi) || !std::isfinite(sun))
            return reject(vsn, psn, "ros_not_finite");
    }
    CSkeletonX* skeleton = dynamic_cast<CSkeletonX*>(item.pVisual);
    std::shared_ptr<const level_transparent::Normals> normals;
    if (!detail::normalsFor(geometry.mesh, skeleton, influences, normals, reject))
        return false;
    draw.ordinal = ordinal;
    draw.family = family;
    draw.distance2 = distance2;
    draw.lod = lod;
    draw.model = std::move(geometry);
    draw.normals = std::move(normals);
    draw.base = std::move(base);
    draw.cube = std::move(cube);
    draw.hemi = hemi;
    draw.sun = sun;
    draw.state = passBlendState(pass);
    return true;
}

// One accepted Lightmap draw on the sorted list: no model payload of any
// kind. The wallmark proof (live binding of this generation, catalog entry,
// live visual identity, null owner, identity transform) plus
// level_wallmark::select with the outer ordinal/visual/distance2/lod. t0 is
// the level base image, t1 the hemi image and t2 the lightmap image, each
// resolved through the shared gloss loader name map with no append; t3 must
// name $user$env_s0 exactly.
template <typename Reject>
inline bool considerLightmapDraw(level_transparent::Draw& draw, const R_dsgraph::_MatrixItemS& item,
    const SPass* pass, float key, uint32_t ordinal,
    const char* vsn, const char* psn, Reject&& reject)
{
    const level_live_bridge::State& live = level_live_bridge::state();
    const auto found = live.visuals.find(item.pVisual);
    if (found == live.visuals.end())
        return reject(vsn, psn, "visual_unmapped");
    const level_live_bridge::Binding& binding = found->second;
    if (binding.generation != live.generation || live.generation == 0)
        return reject(vsn, psn, "generation_mismatch", false);
    if (!binding.normal.valid)
        return reject(vsn, psn, "normal_ref_invalid");
    if (binding.type != level_wallmark::kTypeFull && binding.type != level_wallmark::kTypeProgressive)
        return reject(vsn, psn, "visual_type_unsupported");
    if (binding.shaderId == 0)
        return reject(vsn, psn, "shader_id_zero");
    if (item.pObject != nullptr)
        return reject(vsn, psn, "owner_unsupported");
    if (!detail::isIdentityMatrix(item.Matrix))
        return reject(vsn, psn, "transform_not_identity");
    const level_catalog::Catalog& cat = level_catalog::instance();
    const level_catalog::VisualEntry* entry = cat.findVisual(binding.visual);
    if (entry == nullptr || entry->shaderId != binding.shaderId)
        return reject(vsn, psn, "shader_id_mismatch");
    if (entry->type != binding.type)
        return reject(vsn, psn, "visual_meta_mismatch");
    const Fvisual* mesh = smart_cast<const Fvisual*>(item.pVisual);
    if (mesh == nullptr)
        return reject(vsn, psn, "visual_cast_failed");
    if (static_cast<uint32_t>(mesh->Type) != entry->type)
        return reject(vsn, psn, "visual_type_mismatch");
    if (mesh->getLevelShaderId() != entry->shaderId)
        return reject(vsn, psn, "shader_id_mismatch");
    if (!level_view::geometryRefsMatch(entry->normal.ref, mesh->lv_normal))
        return reject(vsn, psn, "normal_ref_mismatch");
    if (pass->T._get() == nullptr || pass->T->size() != 4u)
        return reject(vsn, psn, "stage_count_invalid");
    const CTexture* stages[4] = {};
    for (const auto& tex : *pass->T._get())
    {
        if (tex.first >= 4u)
            return reject(vsn, psn, "stage_unexpected");
        if (stages[tex.first] != nullptr)
            return reject(vsn, psn, "stage_duplicate");
        stages[tex.first] = tex.second._get();
        if (stages[tex.first] == nullptr)
            return reject(vsn, psn, "stage_null");
    }
    for (uint32_t s = 0; s < 4u; ++s)
    {
        if (stages[s] == nullptr)
            return reject(vsn, psn, "stage_missing");
    }
    const char* envName = stages[3]->cName.c_str();
    if (envName == nullptr || std::strcmp(envName, "$user$env_s0") != 0)
        return reject(vsn, psn, "env_slot_unexpected");
    const level_gloss_loader::State& gloss = level_gloss_loader::state();
    uint32_t ids[3] = {};
    for (uint32_t s = 0; s < 3u; ++s)
    {
        const char* raw = stages[s]->cName.c_str();
        const std::string name = (raw != nullptr) ? level_gloss_loader::normalizeName(raw) : std::string{};
        if (name.empty())
            return reject(vsn, psn, "stage_bad_name");
        const auto image = gloss.nameToId.find(name);
        if (image == gloss.nameToId.end())
            return reject(vsn, psn, "stage_image_unmapped");
        ids[s] = image->second;
    }
    if (!std::isfinite(key) || key < 0.f)
        return reject(vsn, psn, "bad_distance");
    const float lod = calcLOD(key);
    level_wallmark::Draw level{};
    if (!level_wallmark::select(cat, level_texture::instance(), ordinal,
            binding.visual, ids[0], key, lod, level))
        return reject(vsn, psn, "select_failed");
    draw.ordinal = ordinal;
    draw.family = level_transparent::Family::Lightmap;
    draw.distance2 = key;
    draw.lod = lod;
    draw.level = level;
    draw.hemiImage = ids[1];
    draw.lightImage = ids[2];
    draw.state = passBlendState(pass);
    return true;
}

// One mapSorted node, visited in the real descending back-to-front order.
// calcLOD and distance2 both come from the real tree key, never item.ssa.
// Skipped screen passes, proven invisible PDA screens and particles retain
// their ordinals. Scope never joins the sorted list.
inline void considerSortedNode(level_transparent::Stream& stream, float key,
    const R_dsgraph::_MatrixItemS& item, const Fmatrix& liveVp,
    uint32_t ordinal, uint32_t dev, uint32_t play, bool pip, bool mainPass)
{
    if (level_live_bridge::state().failed)
        return;
    if (stream.sorted.size() >= level_transparent::kMaxDraws)
    {
        failRow("sorted_draw_limit");
        return;
    }
    auto reject = [&](const char* vsn, const char* psn, const char* reason, bool drawLocal = true) {
        if (drawLocal && level_preview::omit(level_preview::Issue::DrawInput, "sorted", reason, vsn, psn))
            return false;
        Msg("LEVELTRANSREJECT %u %u %s %.64s %.64s %u %s", dev, play, pip ? "pip" : "main",
            vsn != nullptr ? vsn : "null", psn != nullptr ? psn : "null",
            level_shadow_bridge::detail::shadowObjectId(item.pObject),
            reason != nullptr ? reason : "unknown");
        level_live_bridge::fail("transparent_harvest_failed");
        return false;
    };
    if (item.pVisual == nullptr)
    {
        reject(nullptr, nullptr, "null_visual");
        return;
    }
    if (item.pVisual->Type == MT_PARTICLE_EFFECT)
        return;
    if (!std::isfinite(key) || key < 0.f)
    {
        reject(nullptr, nullptr, "bad_distance");
        return;
    }
    if (item.se == nullptr)
    {
        reject(nullptr, nullptr, "null_shader_element");
        return;
    }
    if (item.se->passes.size() != 1u)
    {
        if (item.se->passes.size() < 2u ||
            !level_preview::omit(level_preview::Issue::PassLayout, "transparent", "single_pass_required"))
            reject(nullptr, nullptr, "single_pass_required");
        return;
    }
    const SPass* pass = item.se->passes[0]._get();
    if (pass == nullptr)
    {
        reject(nullptr, nullptr, "null_pass");
        return;
    }
    const char* vsn = detail::vsName(pass);
    const char* psn = detail::psName(pass);
    if (vsn == nullptr || psn == nullptr)
    {
        reject(vsn, psn, "pass_shader_missing");
        return;
    }
    const SHS* hs = pass->hs._get();
    const SDS* ds = pass->ds._get();
    if ((hs != nullptr && hs->present) || (ds != nullptr && ds->present))
    {
        if (!level_preview::omit(level_preview::Issue::Shader, "transparent", "hsds_present", vsn, psn))
            reject(vsn, psn, "hsds_present");
        return;
    }
    uint32_t influences = 0;
    if (!detail::influenceOf(item.pVisual, vsn, psn, influences, reject))
        return;
    // Proven-zero PDA screen: skipped with a LEVELZPDA row (ordinal stays
    // consumed), never classified, never equated with Scope; an active
    // screen or wrong permutation fails here with the live diagnostic.
    if (detail::trySkipPda(pass, item.pVisual, vsn, psn, influences,
            level_shadow_bridge::detail::shadowObjectId(item.pObject), ordinal, dev, play,
            pip, 2u, "sorted"))
        return;
    if (detail::r4LayoutImpossible(pass, item.pVisual))
    {
        // The ordinal stays consumed, nothing joins the stream.
        Msg("LEVELZTL %u %u %s 2 %u %.64s", dev, play, pip ? "pip" : "main", ordinal, vsn);
        return;
    }
    level_transparent::Family family{};
    if (!level_transparent::classify(vsn, psn, influences, family))
    {
        if (level_preview::omit(level_preview::Issue::Shader, "sorted", "unknown_pair", vsn, psn))
        {
            distortionNotDrawn(item.pObject, vsn);
            return;
        }
        reject(vsn, psn, "unknown_pair");
        return;
    }
    if (family == level_transparent::Family::Scope)
    {
        if (!level_preview::omit(level_preview::Issue::PassLayout, "transparent", "scope_reserved_sorted", vsn, psn))
            reject(vsn, psn, "scope_reserved_sorted");
        return;
    }
    if (family == level_transparent::Family::Glass)
    {
        if (!level_preview::omit(level_preview::Issue::PassLayout, "transparent", "glass_sorted_only", vsn, psn))
            reject(vsn, psn, "glass_sorted_only");
        return;
    }
    level_transparent::Draw draw{};
    if (family == level_transparent::Family::Lightmap)
    {
        if (!considerLightmapDraw(draw, item, pass, key, ordinal, vsn, psn, reject))
            return;
    }
    else if (!considerModelDraw(draw, item, pass, liveVp, ordinal, calcLOD(key), key,
            family, influences, vsn, psn, mainPass, reject))
    {
        return;
    }
    stream.sorted.push_back(std::move(draw));
}

// One mapDistort item, visited pass then item order with calcLOD(item.ssa)
// and distance2 exactly 0. Skipped entries including Scope retain their ordinals.
// Only Glass joins the distort list.
inline void considerDistortItem(level_transparent::Stream& stream, const SPass* pass,
    const R_dsgraph::_MatrixItem& item, const Fmatrix& liveVp,
    uint32_t ordinal, uint32_t dev, uint32_t play, bool pip, bool mainPass)
{
    if (level_live_bridge::state().failed)
        return;
    if (stream.distort.size() >= level_transparent::kMaxDraws)
    {
        failRow("distort_draw_limit");
        return;
    }
    auto reject = [&](const char* vsn, const char* psn, const char* reason) {
        if (level_preview::omit(level_preview::Issue::DrawInput, "distort", reason, vsn, psn))
            return false;
        Msg("LEVELTRANSREJECT %u %u %s %.64s %.64s %u %s", dev, play, pip ? "pip" : "main",
            vsn != nullptr ? vsn : "null", psn != nullptr ? psn : "null",
            level_shadow_bridge::detail::shadowObjectId(item.pObject),
            reason != nullptr ? reason : "unknown");
        level_live_bridge::fail("transparent_harvest_failed");
        return false;
    };
    if (item.pVisual == nullptr)
    {
        reject(nullptr, nullptr, "null_visual");
        return;
    }
    if (item.pVisual->Type == MT_PARTICLE_EFFECT)
        return;
    if (pass == nullptr)
    {
        reject(nullptr, nullptr, "null_pass");
        return;
    }
    const char* vsn = detail::vsName(pass);
    const char* psn = detail::psName(pass);
    if (vsn == nullptr || psn == nullptr)
    {
        reject(vsn, psn, "pass_shader_missing");
        return;
    }
    const SHS* hs = pass->hs._get();
    const SDS* ds = pass->ds._get();
    if ((hs != nullptr && hs->present) || (ds != nullptr && ds->present))
    {
        if (!level_preview::omit(level_preview::Issue::Shader, "transparent", "hsds_present", vsn, psn))
            reject(vsn, psn, "hsds_present");
        return;
    }
    uint32_t influences = 0;
    if (!detail::influenceOf(item.pVisual, vsn, psn, influences, reject))
        return;
    // Proven-zero PDA screen: skipped with a LEVELZPDA row (ordinal stays
    // consumed), never classified, never equated with Scope; an active
    // screen or wrong permutation fails here with the live diagnostic.
    if (detail::trySkipPda(pass, item.pVisual, vsn, psn, influences,
            level_shadow_bridge::detail::shadowObjectId(item.pObject), ordinal, dev, play,
            pip, 3u, "distort"))
        return;
    if (detail::r4LayoutImpossible(pass, item.pVisual))
    {
        // The ordinal stays consumed, nothing joins the stream.
        Msg("LEVELZTL %u %u %s 3 %u %.64s", dev, play, pip ? "pip" : "main", ordinal, vsn);
        return;
    }
    level_transparent::Family family{};
    if (!level_transparent::classify(vsn, psn, influences, family))
    {
        if (level_preview::omit(level_preview::Issue::Shader, "distort", "unknown_pair", vsn, psn))
        {
            distortionNotDrawn(item.pObject, vsn);
            return;
        }
        reject(vsn, psn, "unknown_pair");
        return;
    }
    if (family == level_transparent::Family::Scope)
    {
        level_scope_lens::distort += pipdlssg::scopeLens(psn) == pipdlssg::ScopeLens::distort;
        return;
    }
    if (family == level_transparent::Family::Lightmap)
    {
        if (!level_preview::omit(level_preview::Issue::PassLayout, "transparent", "lightmap_sorted_only", vsn, psn))
            reject(vsn, psn, "lightmap_sorted_only");
        return;
    }
    if (family != level_transparent::Family::Glass)
    {
        if (!level_preview::omit(level_preview::Issue::PassLayout, "transparent", "family_distort_only", vsn, psn))
            reject(vsn, psn, "family_distort_only");
        return;
    }
    level_transparent::Draw draw{};
    if (!considerModelDraw(draw, item, pass, liveVp, ordinal, calcLOD(item.ssa), 0.f,
            family, influences, vsn, psn, mainPass, reject))
        return;
    stream.distort.push_back(std::move(draw));
}

// Passive mapSorted/mapDistort harvest of this view: called after the
// emissive harvest and before level_live_bridge::commit. Arms on the exact
// -level_fx run with an active shadow stream and an active forward stream of
// the same generation (main and PiP playback alike; a loading view never
// carries either); every unarmed path returns before touching anything. The
// mapSorted walk mirrors level_particle_bridge.h (right-left from the public
// begin() root) as a bounded local iterative pass with a local LIFO stack:
// no recursion, no statics, no global mutable scratch - every byte lives in
// this frame or in out. The maps are never cleared, never rendered and never
// mutated. Guarded by a catch-all that poisons instead of propagating.
inline void harvest(R_dsgraph_structure& dsgraph, level_live_bridge::SunInput& out,
    uint32_t dev, uint32_t play, bool pip)
{
    if (!level_lighting_bridge::fx() || !level_lighting_bridge::active())
        return;
    if (level_live_bridge::state().failed || !out.stream.active || !out.forward.active)
        return;
    if (!level_live_bridge::collecting())
    {
        failRow("trans_not_collecting");
        return;
    }
    if (dsgraph.context_id != CHW::IMM_CTX_ID)
    {
        failRow("trans_non_immediate_context");
        return;
    }
    if (out.forward.generation == 0 || out.forward.generation != out.stream.generation)
    {
        failRow("trans_generation_mismatch");
        return;
    }
    if (!level_gloss_loader::state().ready)
    {
        failRow("trans_gloss_not_ready");
        return;
    }

    out.transparent = level_transparent::Stream{};
    out.transparent.active = true;
    out.transparent.generation = out.forward.generation;
    // Live m_affects word, the exact cl_pda_params setup value, shared with
    // the emissive stream of this view.
    const float affects = shader_exports.get_pda_params().x;
    if (!std::isfinite(affects))
    {
        failRow("trans_affects_not_finite");
        return;
    }
    out.transparent.affects = affects;

    // Current full transform: bitwise the live viewProjection the commit
    // joins this stream against.
    static_assert(sizeof(Fmatrix) == 16u * sizeof(float), "live VP must copy the full camera matrix");
    Fmatrix liveVp;
    static_assert(sizeof(liveVp) == sizeof(Device.mFullTransform), "live VP must copy the full camera matrix");
    std::memcpy(&liveVp, &Device.mFullTransform, sizeof(liveVp));

    // Actual phase from the dsgraph, the same source render_item reads for
    // apply_object's main_pass: update_smooth runs on PHASE_NORMAL only.
    const bool mainPass = (dsgraph.phase == CRender::PHASE_NORMAL);

    try
    {
        std::vector<const R_dsgraph::mapSorted_T::value_type*> stack;
        stack.reserve(64);
        const R_dsgraph::mapSorted_T::value_type* current =
            dsgraph.mapSorted.empty() ? nullptr : dsgraph.mapSorted.begin();
        uint32_t ordinal = 0;
        while ((current != nullptr || !stack.empty()) && !level_live_bridge::state().failed)
        {
            if (ordinal >= level_transparent::kMaxDraws)
            {
                failRow("sorted_traverse_limit");
                break;
            }
            while (current != nullptr)
            {
                // Bound the discovered set too: stack depth plus consumed
                // ordinals never exceeds the draw cap, so a degenerate chain
                // cannot grow the local stack without bound.
                if (stack.size() >= level_transparent::kMaxDraws - ordinal)
                {
                    failRow("sorted_traverse_limit");
                    return;
                }
                stack.push_back(current);
                current = current->right;
            }
            current = stack.back();
            stack.pop_back();
            considerSortedNode(out.transparent, current->first, current->second, liveVp, ordinal, dev, play, pip, mainPass);
            ++ordinal;
            current = current->left;
        }
        if (level_live_bridge::state().failed)
            return;
        // mapHUDSorted, which R4 draws after mapSorted under the HUD
        // transform: the same walk, its entries last and marked kHudState.
        if (!pip && !dsgraph.mapHUDSorted.empty())
        {
            Fmatrix hudVp;
            std::memcpy(&hudVp, &Device.mFullTransform_hud, sizeof(hudVp));
            current = dsgraph.mapHUDSorted.begin();
            while ((current != nullptr || !stack.empty()) && !level_live_bridge::state().failed)
            {
                while (current != nullptr)
                {
                    if (ordinal >= level_transparent::kMaxDraws ||
                        stack.size() >= level_transparent::kMaxDraws - ordinal)
                    {
                        failRow("sorted_traverse_limit");
                        return;
                    }
                    stack.push_back(current);
                    current = current->right;
                }
                current = stack.back();
                stack.pop_back();
                const dxRender_Visual* visual = current->second.pVisual;
                // HUD particles have no route yet; never skip them silently.
                if (visual != nullptr &&
                    (visual->Type == MT_PARTICLE_EFFECT || visual->Type == MT_PARTICLE_GROUP))
                {
                    failRow("hud_sorted_particle");
                    return;
                }
                const size_t before = out.transparent.sorted.size();
                considerSortedNode(out.transparent, current->first, current->second, hudVp, ordinal, dev, play, pip, mainPass);
                if (out.transparent.sorted.size() != before)
                {
                    level_transparent::Draw& draw = out.transparent.sorted.back();
                    if (draw.family == level_transparent::Family::Lightmap)
                    {
                        failRow("hud_sorted_lightmap");
                        return;
                    }
                    draw.state |= level_transparent::kHudState;
                }
                ++ordinal;
                current = current->left;
            }
            if (level_live_bridge::state().failed)
                return;
        }
        ordinal = 0;
        for (const auto& group : dsgraph.mapDistort)
        {
            if (level_live_bridge::state().failed)
                return;
            if (group.second.items == nullptr)
            {
                failRow("distort_group_invalid");
                return;
            }
            for (const auto& item : *group.second.items)
            {
                if (ordinal >= level_transparent::kMaxDraws)
                {
                    failRow("distort_traverse_limit");
                    return;
                }
                considerDistortItem(out.transparent, group.first, item, liveVp, ordinal, dev, play, pip, mainPass);
                ++ordinal;
            }
        }
    }
    catch (...)
    {
        failRow("trans_harvest_exception");
    }
}

} // namespace level_transparent_bridge
