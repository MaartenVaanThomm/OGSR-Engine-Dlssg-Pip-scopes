// R4 render_rain (the rain occlusion map) harvested for the native-only view, plus
// the constants of CRenderTarget::draw_rain. Author: Claude Sonnet 5.6.
// -level_wet_omit: the omit negative (harvest runs, the passes are not recorded).
#pragma once
#include "../../Include/r5_diag_gate.h"

#include "level_shadow_bridge.h"
#include "level_storm_bridge.h"

#include <cwchar>
#include <optional>

#include "../../Include/texture_meta.h"

namespace level_wet_bridge
{
// Call where the native path harvests local lights: after the sun contexts are
// released, before the view commit. Leaves level_storm_bridge::pendingWet empty
// when R4 would not wet surfaces, or on a named skip.
inline void harvest(CRender& renderer, render_rain& rain, u32 dev, u32 play, bool pip)
{
    static const bool omit = r5_diag_gate::has("-level_wet_omit");
    level_storm_bridge::pendingWet.reset();
    static bool skipLogged = false;
    const auto skip = [&](const char* reason) {
        if (!skipLogged)
            Msg("R5OMIT %u wet not_drawn=wet_surfaces reason=%s", dev, reason);
        skipLogged = true;
    };

    rain.init(); // R4's gate: r3_dynamic_wet_surfaces and nonzero rain/wetness
    if (!rain.o.active)
        return;
    // Parks the phase on every way out, as R4's sync() does each frame: nothing else syncs r_rain in native mode,
    // and a phase left active makes reset_native() render on the released context. last_active stays.
    struct Park
    {
        CRender& renderer;
        render_rain& rain;
        ~Park()
        {
            renderer.release_context(rain.context_id);
            rain.o.active = false;
        }
    } const park{renderer, rain};
    const level_gloss_loader::State& gloss = level_gloss_loader::state();
    auto& env = g_pGamePersistent->Environment();
    if ((!gloss.windNone && (!gloss.windArmed || gloss.windImage == level_gloss::unused)) || !env.CurrentEnv)
    {
        skip("wind_not_loaded");
        return;
    }

    auto wet = std::make_shared<level_storm::Wet>();
    wet->generation = level_live_bridge::state().generation;
    wet->edge = std::min<u32>(renderer.o.rain_smapsize, level_local::kPreviewMaxEdge);
    wet->wind.image = gloss.windImage;
    wet->wind.none = gloss.windNone;
    wet->wind.direction = env.CurrentEnv->wind_direction;
    wet->wind.velocity = env.CurrentEnv->wind_velocity;
    wet->wind.anim[0] = env.wind_anim.x;
    wet->wind.anim[1] = env.wind_anim.y;
    wet->wind.anim[2] = env.wind_anim.z;
    wet->wind.setup[0] = ps_ssfx_wind_trees.x;
    wet->wind.setup[1] = ps_ssfx_wind_trees.y;
    wet->wind.setup[2] = ps_ssfx_wind_trees.z;
    wet->wind.setup[3] = ps_ssfx_wind_trees.w;

    rain.calculate();
    const Fmatrix combine = rain.RainLight.X.D[0].combine;
    R_dsgraph_structure& graph = renderer.get_context(rain.context_id);
    uint32_t pending = 0;
    // R4 render_rain draws the map without tree crowns: leaves do not keep rain off.
    // -level_wet_branches: the negative, crowns cast as before.
    static const bool branches = r5_diag_gate::has("-level_wet_branches");
    const bool collected = level_shadow_bridge::collectShadowGraph(graph, rain.context_id, combine,
        wet->wind.image, dev, play, pip, wet->map, pending, true, true, !branches);
    if (!collected)
    {
        skip("rain_map_caster_unsupported"); // the LEVELLOCALREJECT row above names it
        return;
    }
    if (omit)
        return;

    wet->waterfall = level_storm_access::load("water\\water_flowing_nmap");
    if (!wet->waterfall)
    {
        skip("texture_missing");
        return;
    }
    // Vanilla water_SBumpVolume is a volume texture that R4 declares Texture2D
    // (a dimension mismatch); it then does not load here and reads zero.
    wet->ripples = level_storm_access::load("water\\water_sbumpvolume");

    // draw_rain: TexelAdjust * combine * inverse view, atlas at 0 and full size.
    const float texel = .5f / static_cast<float>(wet->edge);
    const Fmatrix adjust = {.5f, 0.f, 0.f, 0.f, 0.f, -.5f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        .5f + texel, .5f + texel, -0.0001f, 1.f};
    Fmatrix clip, viewToMap;
    clip.mul(adjust, combine);
    viewToMap.mul(clip, Device.mInvView);
    level_storm::WetConstants& c = wet->constants;
    static_assert(sizeof(Fmatrix) == 16 * sizeof(float));
    std::memcpy(c.viewToMap, &viewToMap, sizeof(c.viewToMap));
    std::memcpy(c.viewToWorld, &Device.mInvView, sizeof(c.viewToWorld));
    std::memcpy(c.view, &Device.mView, sizeof(c.view));
    std::memcpy(c.projection, &Device.mProject, sizeof(c.projection));
    c.rain[0] = env.CurrentEnv->rain_density;
    c.rain[1] = env.wetness_factor;
    c.rain[2] = Device.fTimeGlobal;
    c.rain[3] = .6f / static_cast<float>(wet->edge); // sample_hw_pcf KERNEL / SMAP_size
    std::memcpy(c.ripples, &ps_ssfx_wetsurfaces_1, sizeof(c.ripples));
    std::memcpy(c.waterfall, &ps_ssfx_wetsurfaces_2, sizeof(c.waterfall));
    c.range[0] = ps_r3_dyn_wet_surf_near;
    c.range[1] = ps_r3_dyn_wet_surf_far;
    c.range[2] = wet->ripples ? 1.f : 0.f;

    if (r5_diag_gate::frameLog())
        Msg("LEVELWET %u %u %s draws=%u trees=%u models=%u edge=%u wetness=%.3f ripples=%u", dev, play,
        pip ? "pip" : "main", static_cast<u32>(wet->map.statics.size()), wet->map.treeBatches, wet->map.dynamic,
        wet->edge, env.wetness_factor, wet->ripples ? 1u : 0u);
    level_storm_bridge::pendingWet = std::move(wet);
}

// R4 render_forward's puddle loop. puddles is CRender::current_level_puddles.
template <class List>
inline void harvestPuddles(const List& list, CFrustum& frustum, float rangeSqr, u32 dev, u32 play, bool pip)
{
    static const bool omit = r5_diag_gate::has("-level_puddles_omit");
    level_storm_bridge::pendingPuddles.reset();
    auto& env = g_pGamePersistent->Environment();
    if (omit || !ps_r2_ls_flags_ext.test(R2FLAGEXT_SSLR) || fis_zero(env.wetness_factor) || !env.CurrentEnv)
        return;

    auto result = std::make_shared<level_storm::Puddles>();
    static_assert(sizeof(Fmatrix) == 16 * sizeof(float));
    for (const auto& puddle : list)
    {
        Fvector center = puddle.xform.c;
        if (Device.vCameraPositionSaved.distance_to_sqr(center) > rangeSqr ||
            !frustum.testSphere_dirty(center, puddle.radius))
            continue;
        level_storm::Puddle& item = result->items.emplace_back();
        std::memcpy(item.world, &puddle.xform, sizeof(item.world));
        item.height = env.wetness_factor * puddle.height;
    }
    if (result->items.empty())
        return;
    result->base = level_storm_access::load("water\\water_water");
    // R4's puddle shader binds water_normal as a sequence: same clock and index as the model textures.
    static const std::optional<texture_meta::Sequence> normalSequence = [] {
        std::optional<texture_meta::Sequence> sequence;
        string_path path{};
        if (FS.exist(path, "$game_textures$", "water\\water_normal", ".seq"))
        {
            texture_meta::readSequence(path, sequence.emplace());
            for (auto& frame : sequence->frames)
                texture_meta::stripSequenceExtension(frame);
        }
        return sequence;
    }();
    const char* normalName = texture_meta::sequenceFrameName(
        "water\\water_normal", normalSequence ? &*normalSequence : nullptr, Device.dwTimeContinual);
    result->normal = level_storm_access::load(normalName);
    if (!result->base || !result->normal)
    {
        static bool logged = false;
        if (!logged)
            Msg("R5OMIT %u wet not_drawn=puddles reason=texture_missing", dev);
        logged = true;
        return;
    }

    // The same values R4's standard constant binders set.
    const auto& desc = *env.CurrentEnv;
    level_storm::PuddleConstants& c = result->constants;
    std::memcpy(c.view, &Device.mView, sizeof(c.view));
    std::memcpy(c.projection, &Device.mProject, sizeof(c.projection));
    const auto set = [](float (&out)[4], float x, float y, float z, float w) {
        out[0] = x;
        out[1] = y;
        out[2] = z;
        out[3] = w;
    };
    const Fvector& eye = Device.vCameraPosition;
    set(c.eye, eye.x, eye.y, eye.z, Device.fTimeGlobal);
    set(c.skyColor, desc.sky_color.x, desc.sky_color.y, desc.sky_color.z, desc.sky_rotation);
    set(c.hemiColor, desc.hemi_color.x, desc.hemi_color.y, desc.hemi_color.z, desc.weight);
    set(c.sunColor, desc.sun_color.x, desc.sun_color.y, desc.sun_color.z, 0.f);
    set(c.sunDir, desc.sun_dir.x, desc.sun_dir.y, desc.sun_dir.z, 0.f);
    const float range = 1.f / (desc.fog_far - desc.fog_near);
    set(c.fogParams, -desc.fog_near * range, desc.fog_near, desc.fog_far, range);
    set(c.fogColor, desc.fog_color.x, desc.fog_color.y, desc.fog_color.z, desc.rain_density);

    if (r5_diag_gate::frameLog())
        Msg("LEVELPUDDLES %u %u %s count=%u wetness=%.3f", dev, play, pip ? "pip" : "main",
        static_cast<u32>(result->items.size()), env.wetness_factor);
    level_storm_bridge::pendingPuddles = std::move(result);
}
} // namespace level_wet_bridge
