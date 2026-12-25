#pragma once
// ABI 14 source values for vk_collect, read where R4 reads them, once per view.
// Read-only apart from the two steps R4's passes would keep state for
// (CRenderTarget::collectPostState). Unset values are refused by the packer.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "../../Include/level_display.h"
#include "../../Include/level_view.h"
#include "../../xr_3da/Render.h"
#include "../xrRender/xrRender_console.h"
#include "level_flare_bridge.h"
#include "level_model_images.h"
#include "r4_rendertarget.h"

#include <algorithm>

extern float ps_lens_flare_sun_blend; // xrRender_console.cpp

namespace vk_display
{
inline level_display::Image image(const char* name)
{
    string_path fixed;
    xr_strcpy(fixed, name);
    if (char* comma = strchr(fixed, ','))
        *comma = 0;
    fix_texture_name(fixed);
    return level_model_images::resolve(fixed);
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
        // Without a texture capture() reports texture_missing and the image stays unset.
        if (quad->texture)
        {
            auto& owner = *static_cast<level_flare_bridge::detail::Access*>(environment.eff_LensFlare);
            flare.image = image(owner.m_Current->m_Gradient.texture.c_str());
        }
        out.flare = std::move(flare);
    }

    out.noiseImage = image("fx\\fx_noise2"); // postprocess.s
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
inline void fill(level_view::View& view, CRender& renderer)
{
    view.heightFog = ps_r2_ls_flags.test(R2FLAG_SSFX_HEIGHT_FOG) != 0;
    view.shadows.twoSided = ps_r2_ls_flags.test(R2FLAG_SMAP_2SIDE) != 0;
    view.local.twoSided = ps_r2_ls_flags.test(R2FLAG_SMAP_LIGHTS_2SIDE) != 0;
    if (!view.pip && view.deferred && g_pGamePersistent)
        view.display = source(view, renderer);
}
} // namespace vk_display
