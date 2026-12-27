#pragma once
// ABI 14 source values for vk_collect, read where R4 reads them, once per view.
// Read-only apart from the two steps R4's passes would keep state for
// (CRenderTarget::collectPostState). Unset values are refused by the packer.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "../../Include/level_display.h"
#include "../../Include/level_view.h"
#include "../../Include/vk_not_drawn.h"
#include "../../xr_3da/IGame_Level.h"
#include "../xrRender/WallmarksEngine.h"
#include "../xrRenderDX10/dx10StateUtils.h"
#include "../../xr_3da/Render.h"
#include "../xrRender/xrRender_console.h"
#include "level_flare_bridge.h"
#include "level_model_images.h"
#include "level_pin_setting.h"
#include "r4_rendertarget.h"

#include <algorithm>

extern float ps_lens_flare_sun_blend; // xrRender_console.cpp

namespace vk_display
{
inline level_display::Image image(const char* name, bool expand565 = false)
{
    string_path fixed;
    xr_strcpy(fixed, name);
    if (char* comma = strchr(fixed, ','))
        *comma = 0;
    fix_texture_name(fixed);
    return level_model_images::resolve(fixed, nullptr, expand565);
}

inline void notDrawn(const char* what, const char* detail)
{
    const std::string line = vk_not_drawn::line(what, detail);
    if (vk_not_drawn::firstTime(line))
        Msg("%s", line.c_str());
}

inline level_display::Source source(const level_view::View& view, CRender& renderer)
{
    level_display::Source out;
    CEnvironment& environment = g_pGamePersistent->Environment();
    CRenderTarget* target = renderer.Target;
    if (!target || !environment.CurrentEnv)
        return out;
    const CEnvDescriptor& env = *environment.CurrentEnv;

    // PhaseSSSS; the packer's shafts are the OGSE mode. MANOWAR is refused at submit.
    out.drawShafts = renderer.Lights.sun_adapted._get() && target->need_to_render_sunshafts() &&
        (ps_r_sunshafts_mode & SS_SS_MASK) == SS_SS_OGSE;
    if (*out.drawShafts)
        out.shafts = level_display::Shafts{
            env.m_fSunShaftsIntensity * 3.3f, ps_r_ss_sunshafts_length, ps_r_ss_sunshafts_radius};

    const std::optional<level_flare::Quad> quad = level_flare_bridge::capture(view.frame, view.play, view.pip);
    out.drawFlare = quad.has_value();
    if (quad)
    {
        level_display::Flare flare{};
        std::memcpy(flare.corners.data(), quad->corners, sizeof(quad->corners));
        std::copy_n(quad->color, 4, flare.color.begin());
        // Resolved even when capture() found no file: the resolver gives R4's placeholder.
        auto& owner = *static_cast<level_flare_bridge::detail::Access*>(environment.eff_LensFlare);
        const char* name = owner.m_Current->m_Gradient.texture.c_str();
        if (!level_display::placeQuad(out.drawFlare, out.flare, std::move(flare), name,
                [](const char* texture) { return image(texture); }))
            notDrawn("sun_gradient_texture", name);
    }

    const std::optional<level_flare::Quad> disc = level_flare_bridge::captureSunDisc(view.frame, view.play, view.pip);
    out.drawSunDisc = disc.has_value();
    if (disc)
    {
        level_display::Flare quadOut{};
        std::memcpy(quadOut.corners.data(), disc->corners, sizeof(disc->corners));
        std::copy_n(disc->color, 4, quadOut.color.begin());
        // A missing file takes R4's placeholder, as for model images.
        auto& owner = *static_cast<level_flare_bridge::detail::Access*>(environment.eff_LensFlare);
        const char* shader = owner.m_Current->m_Source.shader.c_str();
        const char* name = owner.m_Current->m_Source.texture.c_str();
        if (!level_display::sourceBlend(shader ? shader : "", quadOut.blend))
        {
            out.drawSunDisc = false;
            notDrawn("sun_source_shader", shader);
        }
        else if (!level_display::placeQuad(out.drawSunDisc, out.sunDisc, std::move(quadOut), name,
                     [](const char* texture) { return image(texture); }))
            notDrawn("sun_disc_texture", name);
    }

    out.noiseImage = image("fx\\fx_noise2", true); // postprocess.s; the game file is 5:6:5
    out.blueNoise = image("fx\\blue_noise");
    if (out.noiseImage) // sets middleGray and final
        target->collectPostState(out, out.noiseImage->width, out.noiseImage->height);

    // cl ssfx_bloom_1 (Blender_Recorder_StandartBinding.cpp:676) leaves z at 0.
    if (!ps_ssfx_bloom_use_presets)
        out.bloom = {ps_ssfx_bloom_1.x, ps_ssfx_bloom_1.y, 0.f, ps_ssfx_bloom_1.w};
    else
        out.bloom = {env.bloom_threshold, env.bloom_exposure, 0.f, env.bloom_sky_intensity};
    out.blur = {ps_ssfx_bloom_2.x, ps_ssfx_bloom_2.y, ps_ssfx_bloom_2.z, ps_ssfx_bloom_2.w};
    out.exposure = ps_r2_img_exposure;
    out.gamma = ps_r2_img_gamma;
    out.saturation = ps_r2_img_saturation;
    out.grading = {ps_r2_img_cg.x, ps_r2_img_cg.y, ps_r2_img_cg.z};
    // m_actor_position.w times fake_sun_flare_params.y.
    out.flareBlend = ps_r2_ls_flags_ext.test(R2FLAGEXT_LENS_FLARE) && r_lens_flare_mode == new_shader_flare
        ? ps_lens_flare_sun_blend : 0.f;
    out.sunDirection = {env.sun_dir.x, env.sun_dir.y, env.sun_dir.z};
    out.sunColor = {env.sun_color.x, env.sun_color.y, env.sun_color.z};
    out.useAces = ps_r2_ls_flags.test(R2FLAGEXT_USE_ACES); // the flag word r4.cpp:872 tests
    out.combineBloom = shader_exports.get_hud_params().x < 1.f || scope_fake_radius <= 0.f;
    return out;
}

// Every view: the two-sided flags and height fog. The main view with a deferred packet: the display section.
// The wallmark engine's marks, what R4 draws in CWallmarksEngine::Render(): once
// per main view, because it also ages and clears them. A shader N7 does not know
// keeps mode 0, which the packer refuses by name.
inline void runtimeWallmarks(level_wallmark::Stream& out, CRender& renderer)
{
    if (!renderer.Wallmarks)
        return;
    xr_vector<CWallmarksEngine::CollectedBatch> batches;
    renderer.Wallmarks->Collect(batches);
    if (batches.empty())
        return;

    Fmatrix proj = Device.mProject;
    proj._43 -= ps_r__WallmarkSHIFT;
    Fvector eye;
    eye.mad(Device.vCameraPosition, Device.vCameraDirection, ps_r__WallmarkSHIFT_V);
    Fmatrix camera, combined;
    camera.build_camera_dir(eye, Device.vCameraDirection, Device.vCameraTop);
    combined.mul(proj, camera);
    std::memcpy(out.runtimeViewProjection, &combined, sizeof(out.runtimeViewProjection));
    const Fvector& p = Device.vCameraPosition;
    const Fvector& d = Device.vCameraDirection;
    out.runtimeEye[0] = p.x, out.runtimeEye[1] = p.y, out.runtimeEye[2] = p.z;
    out.runtimeDirection[0] = d.x, out.runtimeDirection[1] = d.y, out.runtimeDirection[2] = d.z;

    static_assert(sizeof(FVF::LIT) == sizeof(level_particles::Vertex));
    for (const auto& batch : batches)
    {
        level_wallmark::RuntimeBatch& b = out.runtime.emplace_back();
        b.vertices.resize(batch.verts.size());
        std::memcpy(b.vertices.data(), batch.verts.data(), batch.verts.size() * sizeof(FVF::LIT));
        b.cull = batch.skeleton ? 1u : 2u;

        const ShaderElement* element = batch.shader->E[0]._get();
        const SPass* pass = element && element->passes.size() == 1 ? element->passes[0]._get() : nullptr;
        if (!pass || !pass->vs._get() || !pass->state._get() || !pass->T._get() || pass->T->empty() ||
            !(*pass->T)[0].second._get())
            continue;
        D3D_BLEND_DESC blend;
        dx10StateUtils::ResetDescription(blend);
        pass->state->state_code.UpdateDesc(blend);
        D3D_DEPTH_STENCIL_DESC depth;
        dx10StateUtils::ResetDescription(depth);
        pass->state->state_code.UpdateDesc(depth);
        const auto& rt0 = blend.RenderTarget[0];
        const uint32_t state = level_wallmark::passMode(rt0.BlendEnable != 0, rt0.BlendOp == D3D_BLEND_OP_ADD,
            rt0.SrcBlend, rt0.DestBlend, depth.DepthWriteMask != D3D_DEPTH_WRITE_MASK_ZERO);
        b.mode = level_wallmark::runtimeMode(pass->vs->cName.c_str(), state, rt0.RenderTargetWriteMask);
        b.image = image((*pass->T)[0].second->cName.c_str());
        if (b.mode == 4u)
            b.blood[0] = ps_ssfx_blood_decals.x, b.blood[1] = ps_ssfx_blood_decals.y;
    }
}

// The bullet tracers R4 draws in CLevel::OnRender, over the post-processed image.
inline void tracers(level_display::Source& out)
{
    if (!g_pGameLevel)
        return;
    shared_str shader, texture;
    g_pGameLevel->CollectTracers(out.tracers, shader, texture);
    if (out.tracers.empty())
        return;
    out.tracerShaderUnknown = xr_strcmp(shader, "effects\\bullet_tracer") != 0;
    out.tracerImage = image(texture.c_str());
}

inline void fill(level_view::View& view, CRender& renderer)
{
    // Interactive play draws with height fog whatever the setting; the gate names height_fog_off.
    view.heightFog = level_pin::allowed() || ps_r2_ls_flags.test(R2FLAG_SSFX_HEIGHT_FOG) != 0;
    view.shadows.twoSided = ps_r2_ls_flags.test(R2FLAG_SMAP_2SIDE) != 0;
    view.local.twoSided = ps_r2_ls_flags.test(R2FLAG_SMAP_LIGHTS_2SIDE) != 0;
    // The packer takes only 2SIDE on and LIGHTS_2SIDE off: interactive play draws so.
    static level_pinned::Note sunCullNote, localCullNote;
    if (level_pin::use(sunCullNote, "r_smap_2side", *view.shadows.twoSided, !*view.shadows.twoSided))
        view.shadows.twoSided = true;
    if (level_pin::use(localCullNote, "r_smap_lights_2side", *view.local.twoSided, *view.local.twoSided))
        view.local.twoSided = false;
    if (!view.pip && view.deferred && g_pGamePersistent)
    {
        view.display = source(view, renderer);
        tracers(*view.display);
        runtimeWallmarks(view.wallmarks, renderer);
    }
}
} // namespace vk_display
