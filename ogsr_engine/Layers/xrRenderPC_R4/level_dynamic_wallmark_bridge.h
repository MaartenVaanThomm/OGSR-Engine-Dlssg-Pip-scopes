// Native-only engine wallmarks (R4's CWallmarksEngine::Render without D3D11):
// ages the marks and hands their triangles to the D3D12 pass.
// Author: Claude Sonnet 5.6 (Claude Code).
#pragma once
#include "../../Include/r5_diag_gate.h"

#include "../../Include/level_dynamic_wallmark.h"
#include "../xrRender/WallmarksEngine.h"
#include "../xrRenderDX10/dx10StateUtils.h"
#include "../xrRenderDX10/r5_device.h"
#include "level_flare_bridge.h"

#include <string>
#include <unordered_map>
#include <unordered_set>

extern float ps_r__WallmarkSHIFT;
extern float ps_r__WallmarkSHIFT_V;
extern Fvector4 ps_ssfx_blood_decals;

namespace level_dynamic_wallmark_bridge
{
namespace detail
{
inline void omitOnce(const char* reason, const char* name)
{
    static std::unordered_set<std::string> logged;
    if (logged.insert(std::string(reason) + name).second)
        Msg("R5OMIT %u dynamic_wallmarks reason=%s name=%s", Device.dwFrame, reason, name);
}

// Fills the batch's state from the slot shader's pass; false when the pass is
// not one of R4's two wallmark shaders.
inline bool describe(Shader* shader, level_dynamic_wallmark::Batch& batch)
{
    ShaderElement* const element = shader ? shader->E[0]._get() : nullptr;
    SPass* const pass = element && element->passes.size() == 1 ? element->passes[0]._get() : nullptr;
    if (!pass || !pass->vs._get() || !pass->ps._get() || !pass->T._get() || !pass->state._get())
        return false;
    const char* vs = pass->vs._get()->cName.c_str();
    const char* ps = pass->ps._get()->cName.c_str();
    if (!xr_strcmp(vs, "effects_wallmark") && !xr_strcmp(ps, "stub_default_ma"))
        batch.blood = false;
    else if (!xr_strcmp(vs, "effects_wallmark_blood") && !xr_strcmp(ps, "effects_wallmark_blood"))
        batch.blood = true;
    else
        return false;

    D3D_BLEND_DESC blend;
    dx10StateUtils::ResetDescription(blend);
    pass->state->state_code.UpdateDesc(blend);
    dx10StateUtils::ValidateState(blend); // color factors in the alpha slots, as the state cache does
    const auto& rt = blend.RenderTarget[0];
    D3D_DEPTH_STENCIL_DESC depth;
    dx10StateUtils::ResetDescription(depth);
    pass->state->state_code.UpdateDesc(depth);
    if (!rt.BlendEnable || rt.BlendOp != D3D_BLEND_OP_ADD || rt.BlendOpAlpha != D3D_BLEND_OP_ADD ||
        blend.AlphaToCoverageEnable || !depth.DepthEnable || depth.DepthFunc != D3D_COMPARISON_LESS_EQUAL ||
        depth.DepthWriteMask != D3D_DEPTH_WRITE_MASK_ZERO)
        return false;
    batch.srcBlend = rt.SrcBlend;
    batch.destBlend = rt.DestBlend;
    batch.srcAlpha = rt.SrcBlendAlpha;
    batch.destAlpha = rt.DestBlendAlpha;
    batch.writeMask = rt.RenderTargetWriteMask;

    const char* textureName = nullptr;
    for (const auto& stage : *pass->T)
    {
        CTexture* const texture = stage.second._get();
        if (texture && texture->cName.size() && texture->cName.c_str()[0] != '$')
            textureName = texture->cName.c_str();
    }
    if (!textureName)
        return false;
    // The flare loader caches one image; wallmarks use many.
    static std::unordered_map<std::string, std::shared_ptr<const level_post_pp::NoiseImage>> cache;
    // A failed load is remembered: it is not read again for every mark.
    const auto [entry, added] = cache.try_emplace(textureName);
    if (added)
    {
        entry->second = level_flare_bridge::detail::load(textureName);
        if (!entry->second)
            omitOnce("texture_missing", textureName);
    }
    batch.texture = entry->second;
    return true;
}
} // namespace detail

inline void harvest(CWallmarksEngine& engine, u32 play, bool pip)
{
    // Local: the batches hold ref_shader. A static one released them from the
    // CRT exit table, after the renderer was gone (access violation on quit).
    xr_vector<CWallmarksEngine::native_batch> marks;
    // R4 ages only in the main pass. Ageing happens even when nothing is drawn.
    engine.Collect(!pip, marks);
    if (marks.empty())
        return;
    if (r5_diag_gate::has("-m3_omit_dynwm"))
    {
        detail::omitOnce("omit_switch", "-");
        return;
    }

    level_dynamic_wallmark::Stream stream;
    stream.frame = Device.dwFrame;
    stream.pip = pip;
    Fmatrix project = Device.mProject;
    project._43 -= ps_r__WallmarkSHIFT;
    Fvector eye;
    eye.mad(Device.vCameraPosition, Device.vCameraDirection, ps_r__WallmarkSHIFT_V);
    Fmatrix view, full;
    view.build_camera_dir(eye, Device.vCameraDirection, Device.vCameraTop);
    full.mul(project, view);
    static_assert(sizeof(stream.viewProjection) == sizeof(Fmatrix), "Fmatrix size mismatch");
    std::memcpy(stream.viewProjection, &full, sizeof(stream.viewProjection));
    stream.bloodScale[0] = ps_ssfx_blood_decals.x;
    stream.bloodScale[1] = ps_ssfx_blood_decals.y;

    for (const auto& source : marks)
    {
        if (source.verts.empty())
            continue;
        level_dynamic_wallmark::Batch batch;
        batch.cullNone = source.skeleton;
        if (!detail::describe(source.shader._get(), batch))
        {
            detail::omitOnce("unsupported_shader", source.shader._get() ? "pass" : "null");
            continue;
        }
        if (!batch.texture)
            continue;
        if (stream.batches.size() == level_dynamic_wallmark::kMaxBatches ||
            source.verts.size() > level_dynamic_wallmark::kMaxVertices - stream.vertices.size())
        {
            detail::omitOnce("capacity", "-");
            break;
        }
        static_assert(sizeof(FVF::LIT) == sizeof(level_dynamic_wallmark::Vertex), "LIT layout mismatch");
        batch.first = static_cast<u32>(stream.vertices.size());
        batch.count = static_cast<u32>(source.verts.size());
        stream.vertices.resize(stream.vertices.size() + source.verts.size());
        std::memcpy(stream.vertices.data() + batch.first, source.verts.data(), source.verts.size() * sizeof(FVF::LIT));
        stream.batches.push_back(std::move(batch));
    }
    if (stream.batches.empty())
        return;
    const u32 triangles = static_cast<u32>(stream.vertices.size() / 3);
    const u32 batches = static_cast<u32>(stream.batches.size());
    if (!r5::enqueueDynamicWallmarks(std::move(stream)))
    {
        detail::omitOnce("rejected", "-");
        return;
    }
    // A row only when the drawn set changes; marks stay for a minute.
    static u32 lastBatches[2]{}, lastTriangles[2]{};
    if (lastBatches[pip] == batches && lastTriangles[pip] == triangles)
        return;
    lastBatches[pip] = batches;
    lastTriangles[pip] = triangles;
    if (r5_diag_gate::frameLog())
        Msg("LEVELDYNWMDRAW %u %u %s batches=%u triangles=%u", Device.dwFrame, play, pip ? "pip" : "main", batches, triangles);
}
} // namespace level_dynamic_wallmark_bridge
