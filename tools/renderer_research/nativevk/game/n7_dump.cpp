// Writes the composed N7 HLSL units of the imported level_*_shader.h headers, so
// compile_n7.py feeds dxc the same bytes the headers give a C++ host.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include "level_shadow_shader.h"
#include "level_shadow_tree_shader.h"
#include "level_shadow_model_shader.h"
#include "level_gbuffer_shader.h"
#include "level_deferred_shader.h"
#include "level_weather_shader.h"
#include "level_surface_shader.h"
#include "level_model_shader.h"
#include "level_rigid_shader.h"
#include "level_skin_shader.h"
#include "level_model_pn_shader.h"
#include "level_wallmark_shader.h"
#include "level_meadow_shader.h"
#include "level_water_shader.h"
#include "level_emissive_shader.h"
#include "level_particle_shader.h"
#include "level_forward_shader.h"
#include "level_transparent_shader.h"
#include "level_distortion_shader.h"
#include "level_flare_shader.h"
#include "level_post_shader.h"
#include "level_post_blur_shader.h"
#include "level_post_dof_shader.h"
#include "level_post_pp_shader.h"
#include "level_post_shafts_shader.h"
#include "level_post_bloom_shader.h"
#include "level_display_shader.h"

#include <fstream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string g = std::string(level_gbuffer::source) + "\n";
    const auto put = [&](const char* name, const std::string& text) {
        std::ofstream file(std::string(argv[1]) + "/" + name + ".hlsl", std::ios::binary);
        file << text;
        return file.good();
    };
    bool ok = true;
    ok = put("shadow_opaque", level_shadow::opaqueVS) && ok;
    ok = put("shadow_cutout_vs", level_shadow::cutoutVS) && ok;
    ok = put("shadow_cutout_ps", level_shadow::cutoutPS) && ok;
    ok = put("shadow_tree", level_shadow_tree::source) && ok;
    ok = put("shadow_model", level_shadow_model::source) && ok;
    ok = put("deferred", g + level_deferred::source) && ok;
    ok = put("weather", level_weather::source) && ok;
    ok = put("surface", g + level_surface::source) && ok;
    ok = put("surface_wind", g + std::string(level_surface::pip_wind_shader::constants) +
        level_surface::pip_wind_shader::resources + std::string(level_surface::pip_wind_shader::math) +
        level_surface::source) && ok;
    ok = put("rigid", g + level_model_shader::source + "\n" + level_rigid::deferredSource) && ok;
    ok = put("skin", g + level_model_shader::source + "\n" + level_skin::deferredSource) && ok;
    ok = put("rigid_pn", g + level_model_shader::source + "\n" + level_rigid::deferredSource + "\n" + level_model_pn::source) && ok;
    ok = put("skin_pn", g + level_model_shader::source + "\n" + level_skin::deferredSource + "\n" + level_model_pn::source) && ok;
    ok = put("wallmark", level_wallmark::source) && ok;
    ok = put("meadow", g + level_meadow_shader::source) && ok;
    ok = put("water", level_water_shader::source) && ok;
    ok = put("emissive", level_emissive_shader::source) && ok;
    ok = put("particle", level_particle_shader::source) && ok;
    ok = put("forward", level_forward_shader::source) && ok;
    ok = put("transparent", level_transparent_shader::source) && ok;
    ok = put("distortion", level_distortion_shader::source) && ok;
    ok = put("flare", level_flare_shader::source) && ok;
    ok = put("post", level_post_shader::source) && ok;
    ok = put("post_blur", level_post_blur_shader::source) && ok;
    ok = put("post_dof", level_post_dof_shader::source) && ok;
    ok = put("post_pp", level_post_pp_shader::source) && ok;
    ok = put("post_shafts", level_post_shafts_shader::source) && ok;
    ok = put("bloom_build", level_post_bloom_shader::source) && ok;
    ok = put("bloom_map", level_post_bloom_shader::map) && ok;
    ok = put("bloom_downsample", level_post_bloom_shader::downsample) && ok;
    ok = put("bloom_upsample", level_post_bloom_shader::upsample) && ok;
    ok = put("bloom_combine", level_post_bloom_shader::combine) && ok;
    ok = put("lum_build", level_display_shader::lumBuild) && ok;
    ok = put("lum_first", level_display_shader::lumFirst) && ok;
    ok = put("lum_filter", level_display_shader::lumFilter) && ok;
    ok = put("lum_adapt", level_display_shader::lumAdapt) && ok;
    ok = put("tonemap", level_display_shader::tonemap) && ok;
    ok = put("combine", level_display_shader::combine) && ok;
    return ok ? 0 : 1;
}
