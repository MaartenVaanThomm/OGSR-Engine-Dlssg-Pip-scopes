#pragma once

// Common
extern ECORE_API u32 r2_SmapCascade0Size, /*r2_SmapCascade1Size,*/ r2_SmapCascade2Size, r2_SmapLightsSize, r2_SmapRainSize;

extern ECORE_API u32 ps_r_pp_aa_mode;
extern ECORE_API u32 ps_r_dlss_preset;
extern ECORE_API u32 ps_r_dlss_quality;
extern ECORE_API u32 ps_r_dlssg_mode;
extern float ps_r_dlssg_fps; // [DLSS-G pacer v2] output frame rate target (base = half)
extern float ps_r_dlssg_latency_margin; // [DLSS-G pacer v2] ms between "frame ready" and its display slot
extern int ps_r_dlssg_limit; // [DLSS-G pacer v2] 1 = just-in-time frame start, 0 = off
extern int ps_r_dlssg_log; // [DLSS-G pacer v2] 1 = $logs$\dlssg_pacing.csv

enum : u32
{
    DLSSG_MODE_OFF = 0,
    DLSSG_MODE_2X  = 1,
    DLSSG_MODE_3X  = 2,
    DLSSG_MODE_4X  = 3,
};

bool R_dlss_is_preset_available(u32 preset);
void R_dlss_refresh_available_presets();
extern char ps_r_dlss_dll_version[64];
extern ECORE_API u32 ps_r_fsr3_quality;
extern float ps_r_dlss_3dss_scale_factor;
extern int ps_r_3dss_pip;
extern int ps_r_3dss_pip_3d_body;
extern int ps_r_3dss_pip_smaa;
extern int ps_r_3dss_pip_details;
extern int ps_r_3dss_pip_scissor;
extern int ps_r_3dss_pip_share_sun;
extern int ps_r_3dss_pip_share_rain;
extern int ps_r_3dss_pip_opt_details_cull; // 1 = PiP pass culls grass slots against the PiP frustum (0 = old behavior)
extern int ps_r_3dss_pip_opt_lens_bounds; // 1 = PiP scissor + cull frustum from the projected lens disc (0 = old behavior)
extern int ps_r_3dss_pip_opt_combine_direct; // 1 = PiP tonemap + bullets render straight into rt_Generic_combine_scope, no copies (0 = old behavior)
extern int ps_r_3dss_pip_opt_skip_dead; // 1 = PiP skips phase_bloom and the rt_zbuffer copy when nothing reads them (0 = old behavior)
extern int ps_r_3dss_pip_opt_mrt_trim; // 1 = PiP leaves rt_Velocity/rt_heat unbound and uncleared when nothing reads them (0 = old behavior)
extern int ps_r_3dss_pip_opt_sun_frustum; // 1 = PiP sun cascades cull casters from the tight lens view (0 = old behavior)
extern int ps_r_3dss_pip_opt_light_faces; // 1 = PiP pass skips shadowed point-light faces outside the PiP frustum (0 = old behavior)
extern float ps_r_3dss_pip_res_scale;
extern float ps_r_3dss_pip_lens_scale;
extern float ps_r_3dss_pip_scope_size;
extern float ps_r_3dss_pip_hud_fov;
extern float ps_r_3dss_pip_z_offset;
extern float ps_r_3dss_pip_zoom_sens;
extern int ps_r_3dss_pip_eyecup; // [PiP eyecup] 1 = prawdziwa muszla oczna rosnie razem z soczewka (SUSAT)
extern float ps_r_3dss_pip_eyecup_flare; // [PiP eyecup] 0 = muszla rosnie rowno, 1 = rozszerza sie od obudowy do krawedzi
extern float ps_r_3dss_pip_eyecup_fit; // [PiP eyecup] 0 = auto (otwor muszli), 0.8..1.2 = promien szkla w promieniach soczewki
extern float ps_r_3dss_pip_eyecup_radius; // [PiP eyecup] 0 = auto, >= 1 = promien muszli w promieniach soczewki
extern float ps_r_3dss_pip_eyecup_depth; // [PiP eyecup] 0 = auto, > 0 = dlugosc muszli w promieniach soczewki
extern float ps_r_3dss_pip_eyecup_body; // [PiP eyecup v2] 0 = tylko muszla (jak v1), 1 = caly korpus lunety rosnie razem ze szklem
extern float ps_r_3dss_pip_lens_ramp; // [PiP okular v4] od jakiej czesci ruchu broni do oka dziala PiP i rosnie skala
extern int ps_r_3dss_pip_cfg; // [PiP okular v3] config broni pip_scopes.ltx wl./wyl.
extern float ps_r_3dss_pip_pupil; // [PiP okular v3] sila dynamicznego cienia zrenicy
extern float ps_r_3dss_pip_pupil_max; // [PiP okular v3] od v5 nieuzywane (zostaje, zeby wpis w user.ltx nie dawal bledu)
extern float ps_r_3dss_pip_pupil_time; // [PiP okular v4] czas uspokojenia oka po ruchu [s]
extern float ps_r_3dss_pip_pupil_turn; // [PiP okular v4c] czulosc na obrot kamery (> 0: cien po stronie obrotu, < 0: po przeciwnej)
extern float ps_r_3dss_pip_pupil_move; // [PiP okular v4] czulosc na ruch ciala
extern int ps_r_3dss_pip_pupil_spring; // [PiP okular v4b] 0 = bez sprezynowania (domyslnie), 1 = sprezyna
extern float ps_r_3dss_pip_pupil_deadzone; // [PiP okular v5] obrot [deg/s], od ktorego soczewka zaczyna sie decentrowac
extern float ps_r_3dss_pip_pupil_full; // [PiP okular v5] obrot [deg/s] dajacy 100% zakrycia
extern float ps_r_3dss_pip_pupil_move_deadzone; // [PiP okular v5] ruch glowy [m/s], od ktorego zaczyna sie cien
extern float ps_r_3dss_pip_pupil_move_full; // [PiP okular v5] ruch glowy [m/s] dajacy 100% zakrycia
extern float ps_r_3dss_pip_pupil_curve; // [PiP okular v5] krzywa: zakrycie = natezenie^krzywa
extern float ps_r_3dss_pip_pupil_attack; // [PiP okular v5] czas narastania cienia [s]
extern float ps_r_3dss_pip_pupil_soft; // [PiP okular v5] szerokosc polcienia [R]
extern float ps_r_3dss_pip_pupil_cap; // [PiP okular v5] najwieksze zakrycie (1 = 100%)
extern int ps_r_3dss_pip_exit_pupil; // exit-pupil model (eye offset from the optical axis, pip_optics.ltx); 0 = previous pupil shadow
extern float ps_r_3dss_pip_eye_pupil; // eye pupil diameter [mm] for the exit-pupil model; 0 = from the adapted scene brightness
extern int ps_r_3dss_pip_aim_log; // 1: log the eye offset and the gun-first follow while aiming through a PiP scope
// [PiP glass] scope glass of branch scope-axis-redone-2 (xrRender_console.cpp, shaders/r3/pip_glass.h)
extern int ps_r_3dss_pip_glass;
extern float ps_r_3dss_pip_glass_transmission;
extern float ps_r_3dss_pip_glass_saturation;
extern float ps_r_3dss_pip_glass_hue;
extern float ps_r_3dss_pip_glass_twilight;
extern float ps_r_3dss_pip_glass_vignette;
extern float ps_r_3dss_pip_glass_vignette_low;
extern float ps_r_3dss_pip_glass_vignette_high;
extern float ps_r_3dss_pip_glass_field_stop;
extern float ps_r_3dss_pip_glass_edge;
extern float ps_r_3dss_pip_glass_distortion;
extern float ps_r_3dss_pip_glass_distortion_start;
extern float ps_r_3dss_pip_glass_chroma;
extern float ps_r_3dss_pip_glass_glow;
extern float ps_r_3dss_pip_glass_glow_threshold;
extern float ps_r_3dss_pip_glass_dispersion;
extern float ps_r_3dss_pip_glass_ghosts;
extern float ps_r_3dss_pip_glass_dirt;
extern float ps_r_3dss_pip_glass_hip_blur;
extern float ps_r_3dss_pip_glass_tube;
extern float ps_r_3dss_pip_glass_rain;

enum : u32
{
    DLSS_QUALITY_DLAA,
    DLSS_QUALITY_QUALITY,
    DLSS_QUALITY_BALANCED,
    DLSS_QUALITY_PERFORMANCE,
    DLSS_QUALITY_ULTRA_PERFORMANCE,
};

enum : u32
{
    FSR3_QUALITY_NATIVE_AA,
    FSR3_QUALITY_QUALITY,
    FSR3_QUALITY_BALANCED,
    FSR3_QUALITY_PERFORMANCE,
    FSR3_QUALITY_ULTRA_PERFORMANCE,
};

extern ECORE_API u32 ps_r_sun_shafts;
extern ECORE_API u32 ps_r_sunshafts_mode;

extern ECORE_API float ps_r_ss_sunshafts_length;
extern ECORE_API float ps_r_ss_sunshafts_radius;
extern ECORE_API float ps_r_prop_ss_radius;
extern ECORE_API float ps_r_prop_ss_blend;
extern ECORE_API float ps_r_prop_ss_sample_step_phase0;
extern ECORE_API float ps_r_prop_ss_sample_step_phase1;

extern float ps_r_alphatest_threshold;

extern ECORE_API Fvector3 ps_r_taa_jitter;
extern Fvector2 ps_r_taa_jitter_full;
extern ECORE_API float ps_r_cas;

extern ECORE_API u32 ps_r_ao_quality; //	=	0;

enum : u32
{
    AO_MODE_GTAO,
    AO_MODE_SSDO
};
extern ECORE_API u32 ps_r_ao_mode;

extern ECORE_API u32 ps_r_sun_quality; //	=	0;

extern ECORE_API int ps_r__LightSleepFrames;

extern ECORE_API float ps_r__WallmarkTTL;
extern ECORE_API float ps_r__WallmarkSHIFT;
extern ECORE_API float ps_r__WallmarkSHIFT_V;

extern ECORE_API float ps_r__GLOD_ssa_start;
extern ECORE_API float ps_r__GLOD_ssa_end;
extern ECORE_API float ps_r__LOD;

extern ECORE_API float ps_r__ssaDISCARD;
extern ECORE_API int ps_r__tf_Anisotropic, ps_r__tf_Anisotropic_SMAP;
extern ECORE_API float ps_r__tf_Mipbias, ps_r__tf_Mipbias_SMAP;

extern float ps_r2_no_details_radius;
extern float ps_r2_no_rain_radius;

// R2
extern ECORE_API float ps_r2_ssaLOD_A;
extern ECORE_API float ps_r2_ssaLOD_B;

// R2-specific
extern ECORE_API Flags64 ps_r2_ls_flags; // r2-only
#define ps_r2_ls_flags_ext ps_r2_ls_flags

extern ECORE_API float ps_r2_df_parallax_h; // r2-only
extern ECORE_API float ps_r2_df_parallax_range; // r2-only
extern ECORE_API float ps_r2_tonemap_middlegray; // r2-only
extern ECORE_API float ps_r2_tonemap_adaptation; // r2-only
extern ECORE_API float ps_r2_tonemap_low_lum; // r2-only
extern ECORE_API float ps_r2_tonemap_amount; // r2-only
extern ECORE_API float ps_r2_ls_bloom_threshold; // r2-only
extern ECORE_API float ps_r2_ls_bloom_speed; // r2-only
extern ECORE_API float ps_r2_mblur; // .5f
extern ECORE_API float ps_r2_ls_depth_scale; // 1.0f
extern ECORE_API float ps_r2_ls_depth_bias; // -0.0001f
extern ECORE_API float ps_r2_ls_squality; // 1.0f
extern ECORE_API float ps_r2_sun_tsm_bias; // 0.0001f
extern ECORE_API float ps_r2_sun_depth_far_scale; // 1.00001f
extern ECORE_API float ps_r2_sun_depth_near_scale; // 1.00001f
extern ECORE_API float ps_r2_sun_lumscale; // 0.5f
extern ECORE_API float ps_r2_sun_lumscale_hemi; // 1.0f
extern ECORE_API float ps_r2_sun_lumscale_amb; // 1.0f

extern ECORE_API float ps_r2_dhemi_sky_scale; // 1.5f
extern ECORE_API float ps_r2_dhemi_light_scale; // 1.f
extern ECORE_API float ps_r2_dhemi_light_flow; // .1f
extern ECORE_API int ps_r2_dhemi_count; // 5
extern ECORE_API float ps_r2_slight_fade; // 1.f

extern float ps_r2_gloss_factor;

extern ECORE_API float ps_r2_img_exposure; // r2-only
extern ECORE_API float ps_r2_img_gamma; // r2-only
extern ECORE_API float ps_r2_img_saturation; // r2-only

extern ECORE_API Fvector ps_r2_img_cg; // r2-only

extern ECORE_API float ps_r3_dyn_wet_surf_near; // 10.0f
extern ECORE_API float ps_r3_dyn_wet_surf_far; // 30.0f

extern ECORE_API int ps_r2_mask_numbers;

extern ECORE_API float ps_r2_rain_drops_intensity;
extern ECORE_API float ps_r2_rain_drops_speed;

extern ECORE_API float ps_r2_visor_refl_intensity;
extern ECORE_API float ps_r2_visor_refl_radius;

extern ECORE_API int ps_pnv_mode;

extern ECORE_API int scope_fake_enabled; // crookr

extern ECORE_API float scope_fake_power; // crookr
extern ECORE_API float scope_fake_radius; // crookr
extern ECORE_API float scope_fake_interp; // crookr

extern ECORE_API Fvector4 ps_scope1_params;
extern ECORE_API Fvector4 ps_scope2_params;
extern ECORE_API Fvector4 ps_scope3_params;

extern ECORE_API float ps_ssfx_wpn_dof_2;
extern Fvector4 ps_ssfx_int_grass_params_1;
extern ECORE_API Fvector4 ps_ssfx_grass_shadows;
extern Fvector3 ps_ssfx_shadow_cascades;
extern ECORE_API Fvector3 ps_ssfx_shadows;
extern Fvector4 ps_ssfx_wind_grass, ps_ssfx_wind_trees;
extern ECORE_API Fvector4 ps_ssfx_rain_1;
extern ECORE_API Fvector4 ps_ssfx_rain_2;
extern ECORE_API Fvector4 ps_ssfx_rain_3;
extern Fvector4 ps_ssfx_florafixes_1, ps_ssfx_florafixes_2;
extern int ps_ssfx_is_underground, ps_ssfx_gloss_method;

// Screen Space Shaders Stuff
extern Fvector4 ps_ssfx_blood_decals;
extern float ps_ssfx_wpn_dof_2;
extern Fvector3 ps_ssfx_shadow_bias;
extern Fvector4 ps_ssfx_lut;

extern ECORE_API int ps_ssfx_bloom_use_presets;
extern ECORE_API Fvector4 ps_ssfx_bloom_1;
extern ECORE_API Fvector4 ps_ssfx_bloom_2;

extern BOOL ps_ssfx_pom_refine, ps_ssfx_terrain_pom_refine;
extern ECORE_API Fvector4 ps_ssfx_pom, ps_ssfx_terrain_pom, ps_ssfx_terrain_offset;
extern Fvector4 ps_ssfx_ssr_1, ps_ssfx_ssr_2;

extern ECORE_API float ps_r__opt_dist;

extern ECORE_API int opt_static_geom;
extern ECORE_API int opt_shadow_geom;

extern int r_back_buffer_count;

enum
{
    old_style_flare,
    new_shader_flare
};
extern u32 r_lens_flare_mode;

enum : u64
{
    R2FLAG_SUN = 1ull << 0,
    R2FLAGEXT_DISABLE_STATIC_LOD = 1ull << 1,
    R2FLAGEXT_DISABLE_STATIC_TREE = 1ull << 2,
    R2FLAG_SUN_DETAILS = 1ull << 3,
    R2FLAG_TONEMAP = 1ull << 4,
    R2FLAGEXT_ENABLE_TESSELLATION = 1ull << 5,
    R2FLAGEXT_WIREFRAME = 1ull << 6,
    R2FLAGEXT_HOM_DEPTH_DRAW = 1ull << 7,
    R2FLAG_SMAP_LIGHTS_2SIDE = 1ull << 8,
    R2FLAGEXT_DISABLE_DYNAMIC = 1ull << 9,
    R2FLAGEXT_DISABLE_PARTICLES = 1ull << 10,
    R2FLAGEXT_DISABLE_HOM = 1ull << 11,
    R2FLAGEXT_RAIN_DROPS = 1ull << 12,
    R2FLAGEXT_RAIN_DROPS_CONTROL = 1ull << 13,
    R2FLAG_EXP_DONT_TEST_UNSHADOWED = 1ull << 14,
    R2FLAG_EXP_DONT_TEST_SHADOWED = 1ull << 15,
    R2FLAG_DBG_TAA_JITTER_ENABLE = 1 << 16,
    R2FLAG_EXP_MT_RAIN_DRAW = 1 << 17,
    R2FLAGEXT_TERRAIN_PARALLAX = 1ull << 18,

    R2FLAG_SSFX_HEIGHT_FOG = 1ull << 19,
    R2FLAG_SSFX_SKY_DEBANDING = 1ull << 20,

    R2FLAG_VOLUMETRIC_LIGHTS = 1ull << 21,

    R2FLAG_STEEP_PARALLAX = 1ull << 22,

    R2FLAG_SMAP_2SIDE = 1ull << 23,
    R2FLAG_EXP_MT_BONES = 1ull << 24,
    R2FLAG_DETAIL_BUMP = 1ull << 25,

    R3FLAG_DYN_WET_SURF = 1ull << 26,
    R3FLAG_VOLUMETRIC_SMOKE = 1ull << 27,

    R2FLAG_SSFX_INDIRECT_LIGHT = 1ull << 28,
    R2FLAG_SSFX_BLOOM = 1ull << 29,

    R2FLAG_EXP_MT_SUN = 1ull << 30,
    R2FLAG_EXP_MT_RAIN = 1ull << 31,
    R2FLAG_EXP_MT_PARTICLES = 1ull << 32,

    R2FLAG_LIGHT_DETAILS = 1ull << 33,
    R2FLAG_LIGHT_NO_DIST_SHADOWS = 1ull << 34,

    R2FLAG_EXP_MT_LIGHTS = 1ull << 35,

    R2FLAGEXT_DISABLE_STATIC_NORMAL = 1ull << 36,
    R2FLAGEXT_DISABLE_STATIC_TREE_PROGRESSIVE = 1ull << 37,
    R2FLAGEXT_DISABLE_STATIC_PROGRESSIVE = 1ull << 38,

    R2FLAGEXT_SUN_ZCULLING = 1ull << 39,
    R2FLAGEXT_SSLR = 1ull << 40,
    R2FLAGEXT_VISOR_REFL = 1ull << 41,
    R2FLAGEXT_VISOR_REFL_CONTROL = 1ull << 42,
    R2FLAGEXT_MASK = 1ull << 43,
    R2FLAGEXT_MASK_CONTROL = 1ull << 44,
    R2FLAGEXT_MT_TEXLOAD = 1ull << 45,
    R2FLAGEXT_SSFX_INTER_BRANCHES = 1ull << 46,
    R2FLAGEXT_MOTION_BLUR = 1ull << 47,
    R2FLAGEXT_DISABLE_SECTORS = 1ull << 48,
    R2FLAGEXT_SSFX_INTER_GRASS = 1ull << 49,
    R2FLAGEXT_FONT_SHADOWS = 1ull << 50,
    R2FLAGEXT_DISABLE_LIGHT = 1ull << 51,

    R2FLAGEXT_SHADER_DBG = 1ull << 52,
    R2FLAGEXT_LENS_FLARE = 1ull << 53,
    R2FLAG_EXP_MT_SUN_DRAW = 1ull << 54,

    R2FLAGEXT_DISABLE_SMAPVIS = 1ull << 55,

    R2FLAGEXT_USE_ACES = 1ull << 56,
    R2FLAGEXT_SSFX_SHADOWS = 1ull << 57,
    R2FLAGEXT_SSFX_SSS = 1ull << 58,
    R2FLAGEXT_SMAP_LOW_LOD = 1ull << 59,
    R2FLAGEXT_SHADER_CACHE = 1ull << 60,
    R2FLAGEXT_DISABLE_PARTICLES_COLLISION = 1ull << 61,
};

extern void xrRender_initconsole();

// Postprocess anti-aliasing types
enum
{
    NO_AA,
    DLSS,
    FSR3,
    TAA,
    SMAA,
};

// Sunshafts types
enum : u32
{
    SS_OFF,

    SS_SS_OGSE,
    SS_SS_MANOWAR,
    SS_SS_MASK,

    SS_VOLUMETRIC,

    SS_COMBINED_OGSE = SS_VOLUMETRIC | SS_SS_OGSE,
    SS_COMBINED_MANOWAR = SS_VOLUMETRIC | SS_SS_MANOWAR,
};
