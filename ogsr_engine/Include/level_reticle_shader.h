#pragma once

// level_reticle_shader.h — Batch 3 first real DX12 generic 3DSS reticle +
// glass composition shader (true post-GS geometry draw into FP16 main target
// post-lens, before recordPost / recordGrade).
// One constexpr HLSL source, with an opt-in active VAL PSO-1 pupil variant.
//
// Input vertices are the exact post-GS level_reticle::Vertex rows (clip-space
// hpos + tc0 + w_P/T/B/N + v_P/T/B/N) uploaded verbatim from R4's CPU replica.
// The pixel shader mirrors the active generic 3dss_reticle.ps optical path:
//   - marked-body discard (tc0.x > 1.5 && s3ds_pip_params.x > 0.5)
//   - PiP enlarged lens UV mapping (glass_lim, bezel_extra, outer_lim = 0.48)
//   - cotangent-frame view tangent + true PiP rigid lock vs legacy project/fisheye
//   - exact RETICLE_TYPE mark texture decode (s_base at t0, proper alpha)
//   - sight bound mask (mark_shadow, mark_shadow_blue) & exit-pupil parallax shadow
//   - LED-illuminated inside walls (s_inside at t3, real alpha even with black mark_color)
//   - scope back image sampling (t_scope at t1) with half-texel pip_lens_clamp_rect
//   - aspect-corrected lens_circle mask gate so wrong-mask control (-lwm) affects
//     the real optical path directly
//   - thick-glass meniscus / dispersion / edge darkening & inner tube wall
//     reflection (pip_thick_glass_sample, pip_mirror_response,
//     pip_tube_wall_reflection) using pip_optics_config.h constants and
//     half-texel pip_lens_clamp_rect clamp on every tap
//   - NO duplicate display tonemap/gamma: writes linear working colour onto the
//     FP16 main target before recordPost / recordGrade.
//
// Deferred / out-of-scope for this generic slice:
//   - s_tonemap / current_lum() (lum defaults to 0.0f floor of 0.35 + 0.65*lum)
//   - cubemap reflections (s_reflection), dirt (s_dirt)
//   - specular sun glint, thermal/NVG, static PSO funnel, SUSAT and skinned VS

#include "level_r4_aces_shader.h"

namespace level_reticle_shader
{

inline constexpr char body[] = R"(
cbuffer ReticleConstants : register(b0)
{
    float4 s3ds_param_1;
    float4 s3ds_param_2;
    float4 s3ds_param_3;
    float4 s3ds_param_4;
    float4 s3ds_pip_params;
    float4 mark_number;
    float4 mark_color;
    float4 m_hud_params;
    float4 pip_lens_clamp_rect;
    float4 screen_res;
    float4 lens_circle;
    float4 misc_params;  // x=ogse_c_screen.x (FOV), y=lensActive, z=hasScope, w=hasBase
    float4 misc_params2; // x=hasInside, y=lensTraceMode, z=PSO pupil draw, w=pip_eyecup_c.w
#ifdef R5_LENS_DISPLAY
    float4 r5_grade;  // scope ACES: xyz = CDL colour (x < 0 off), w = saturation; r5_sun_w.w = CDL exposure
    float4 r5_domain; // x = the exposure scale grade uses this frame, yzw = eye_position
    float4 r5_sun_w;  // xyz = L_sun_dir_w
#endif
#ifdef OGSR_RETICLE_PSO_PUPIL
    float4 pip_eyecup_p;
#endif
};

Texture2D<float4> t_base   : register(t0);
Texture2D<float4> t_scope  : register(t1);
Texture2D<float4> t_scene  : register(t2);
Texture2D<float4> t_inside : register(t3);

SamplerState smp_base     : register(s0);
SamplerState smp_rtlinear : register(s1);

#define PI 3.1415926f

#define RT_NONE       0
#define RT_LED        1
#define RT_LED_MASKED 2
#define RT_ACOG       3
#define RT_SPECTER    4
#define RT_GIPERON    5
#define RT_SCREEN     6
#define RT_ADDITIVE   7

#define ST_NVG_BLUR        0
#define ST_PARALLAX_SHADOW 1
#define ST_SEE_THROUGH     2
#define ST_CHROMATISM      4

// Mirrors pip_optics_config.h (active generic PiP thick-glass & tube wall constants)
#define PIP_GLASS_START           0.56f
#define PIP_GLASS_BEND            0.38f
#define PIP_GLASS_DISPERSION      0.14f
#define PIP_GLASS_SOFTNESS        0.004f
#define PIP_GLASS_TAPS            33
#define PIP_TUBE_REFL_STRENGTH    2.4f
#define PIP_TUBE_RIM_CRISP        1.75f
#define PIP_GLASS_EDGE_DARK       0.26f

#define PIP_MIRROR_START          0.82f
#define PIP_MIRROR_POWER          1.48f
#define PIP_MIRROR_ROUGH_TANG     0.032f
#define PIP_MIRROR_ROUGH_RAD      0.028f
#define PIP_MIRROR_BAFFLE_FALLOFF 0.6f

#define SETTING(settings, shift) ((settings) & (1 << (shift)))

struct VSInput
{
    float4 hpos : POSITION0;
    float2 tc0  : TEXCOORD0;
    float3 w_P  : POSITION1;
    float3 w_T  : TANGENT0;
    float3 w_B  : BINORMAL0;
    float3 w_N  : NORMAL0;
    float3 v_P  : POSITION2;
    float3 v_T  : TANGENT1;
    float3 v_B  : BINORMAL1;
    float3 v_N  : NORMAL1;
};

struct PSInput
{
    float4 hpos : SV_Position;
    float2 tc0  : TEXCOORD0;
    float3 w_P  : POSITION0;
    float3 w_T  : TANGENT0;
    float3 w_B  : BINORMAL0;
    float3 w_N  : NORMAL0;
    float3 v_P  : POSITION1;
    float3 v_T  : TANGENT1;
    float3 v_B  : BINORMAL1;
    float3 v_N  : NORMAL1;
};

PSInput VSMain(VSInput input)
{
    PSInput o;
    o.hpos = input.hpos;
    o.tc0  = input.tc0;
    o.w_P  = input.w_P;
    o.w_T  = input.w_T;
    o.w_B  = input.w_B;
    o.w_N  = input.w_N;
    o.v_P  = input.v_P;
    o.v_T  = input.v_T;
    o.v_B  = input.v_B;
    o.v_N  = input.v_N;
    return o;
}

#ifdef R5_LENS_DISPLAY
// Grade's pure-glass map (exposure, x/(1+x), sRGB) and its inverse. R4's glass
// terms are written for display values.
float3 r5ToDisplay(float3 c)
{
    float3 x = max(c * r5_domain.x, 0.0f);
    x /= 1.0f + x;
    return x <= 0.0031308f ? 12.92f * x : 1.055f * pow(x, 1.0f / 2.4f) - 0.055f;
}
float3 r5ToLinear(float3 d)
{
    d = clamp(d, 0.0f, 0.9999f);
    const float3 y = d <= 0.04045f ? d / 12.92f : pow((d + 0.055f) / 1.055f, 2.4f);
    return min(y / (1.0f - y) / r5_domain.x, 65504.0f);
}
// A scope sample as R4's pip_out holds it: tonemapped with the main view's ACES
// and CDL. r5ToDisplay stays the exact inverse of r5ToLinear for grade.
float3 r5ScopeDisplay(float3 c)
{
    float3 display = r5ToDisplay(c);
    [branch] if (r5_grade.x >= 0.0f)
        display = saturate(r4MainAcesDisplay(max(c * r5_domain.x, 0.0f), r5_grade.xyz, r5_sun_w.w, r5_grade.w));
    return display;
}
// R4's lensOverlayResponse as grade applies it to the reticle layers.
float3 r5OverlayResponse(float3 rgb)
{
    const float3 x = rgb * r5_domain.x;
    return x * (1.0f + x / (1.7f * 1.7f)) / (1.0f + x);
}
// The bezel is a scaled display sample of the housing; grade has that map.
static float3 r5_bezel_sample; // xy = centre uv, z = outer radius in pixels
static float r5_bezel_factor;
// The pixel's world position and tangent frame, for the bezel lighting.
static float3 r5_w_P, r5_w_T, r5_w_B, r5_w_N;
#endif

bool pip_clamp_active()
{
    return pip_lens_clamp_rect.z >= pip_lens_clamp_rect.x;
}

float4 pip_prev_sample(float2 uv)
{
    float2 cuv = pip_clamp_active()
        ? clamp(uv, pip_lens_clamp_rect.xy, pip_lens_clamp_rect.zw)
        : saturate(uv);
    return t_scope.SampleLevel(smp_rtlinear, cuv, 0.0f);
}

float4 pip_prev_sample0(float2 uv)
{
    return pip_prev_sample(uv);
}

float3x3 cotangent_frame_dd(float3 N, float3 dp1, float3 dp2, float2 duv1, float2 duv2)
{
    float3 dp2perp = cross(dp2, N);
    float3 dp1perp = cross(N, dp1);
    float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    float3 B = dp2perp * duv1.y + dp1perp * duv2.y;

    float maxSq = max(dot(T, T), dot(B, B));
    if (!(maxSq > 1e-36f) || maxSq >= 1e36f)
        return float3x3(float3(0.0f, 0.0f, 0.0f), float3(0.0f, 0.0f, 0.0f), N);
    float invmax = rsqrt(maxSq);
    return float3x3(T * invmax, B * invmax, N);
}

float3x3 cotangent_frame(float3 N, float3 P, float2 uv)
{
    return cotangent_frame_dd(N, ddx(P), ddy(P), ddx(uv), ddy(uv));
}

float2 lg_pixels(float2 dtc, float2 a, float2 b, float det)
{
    return float2(b.y * dtc.x - b.x * dtc.y, -a.y * dtc.x + a.x * dtc.y) / det;
}

// Mirrors 3dss_reticle.ps sample_real_housing_light: samples the real deferred-lit
// lower scope housing / mount below the lens rim rather than scenery at screen_tc.
// Single initialized return and safe determinant satisfy D3DCompile /O3 strict checks.
float3 sample_real_housing_light(float2 screen_tc, float2 tc_mesh, float r_mesh, float outer_lim, float2 m_a, float2 m_b)
{
    float3 result = float3(0.0f, 0.0f, 0.0f);
    float m_det = m_a.x * m_b.y - m_b.x * m_a.y;
#ifdef R5_LENS_DISPLAY
    r5_bezel_sample = float3(screen_tc, 0.0f);
#endif
    if (abs(m_det) < 1e-14f)
    {
        result = t_scene.SampleLevel(smp_rtlinear, saturate(screen_tc), 0.0f).rgb;
    }
    else
    {
        float safe_det = (m_det >= 0.0f) ? max(m_det, 1e-14f) : min(m_det, -1e-14f);
        float2 px_from_center = lg_pixels(tc_mesh - 0.5f, m_a, m_b, safe_det);
        float px_len = max(length(px_from_center), 1e-4f);
        float2 center_scr = screen_tc - px_from_center * screen_res.zw;
        float outer_r_px = px_len * (outer_lim / max(r_mesh, 1e-4f));
#ifdef R5_LENS_DISPLAY
        r5_bezel_sample = float3(center_scr, outer_r_px);
#endif

        float2 b0 = clamp(center_scr + float2(-0.34f, 1.03f) * outer_r_px * screen_res.zw, float2(0.002f, 0.002f), float2(0.998f, 0.998f));
        float2 b1 = clamp(center_scr + float2( 0.00f, 1.08f) * outer_r_px * screen_res.zw, float2(0.002f, 0.002f), float2(0.998f, 0.998f));
        float2 b2 = clamp(center_scr + float2( 0.34f, 1.03f) * outer_r_px * screen_res.zw, float2(0.002f, 0.002f), float2(0.998f, 0.998f));

        float3 c0 = t_scene.SampleLevel(smp_rtlinear, b0, 0.0f).rgb;
        float3 c1 = t_scene.SampleLevel(smp_rtlinear, b1, 0.0f).rgb;
        float3 c2 = t_scene.SampleLevel(smp_rtlinear, b2, 0.0f).rgb;
        result = (c0 + c1 + c2) * (1.0f / 3.0f);
    }
    return result;
}

// Thick curved meniscus + fold-over wrap with spectral RGB dispersion & smooth continuous tangential softness
// Mirrors 3dss_reticle.ps pip_thick_glass_sample (each tap routed through pip_prev_sample0 for half-texel clamp).
float3 pip_thick_glass_sample(float2 back_tc, float r_norm, float2 dir, float uv_scale, float2 a, float2 b, float det)
{
    float u = saturate((r_norm - PIP_GLASS_START) / max(1.0f - PIP_GLASS_START, 1e-4f));
    float inward_norm = PIP_GLASS_BEND * (0.45f * pow(u, 2.2f) + 0.55f * pow(u, 3.6f));
    float2 dtc_base = -dir * (0.5f * inward_norm);
    float2 tang = float2(-dir.y, dir.x);
    float tang_blur = PIP_GLASS_SOFTNESS * pow(u, 2.2f);

    float3 sum = float3(0.0f, 0.0f, 0.0f);
    float3 wsum = float3(0.0f, 0.0f, 0.0f);
    int taps = max(PIP_GLASS_TAPS, 3);
    float inv_taps = 1.0f / float(taps - 1);

    [loop] for (int i = 0; i < taps; ++i)
    {
        float s = float(i) * inv_taps;
        float sp = 2.0f * s - 1.0f;
        float k = 1.0f + PIP_GLASS_DISPERSION * sp;

        float t_wave = sin(float(i) * 2.39996323f);
        float t_jit = t_wave * (0.35f + 0.65f * abs(sp)) * tang_blur;
        float2 dtc = dtc_base * k + tang * t_jit;
        float2 uv_off = lg_pixels(dtc, a, b, det) * screen_res.zw * uv_scale;
        float2 suv = clamp(back_tc + uv_off, float2(0.002f, 0.002f), float2(0.998f, 0.998f));

        float3 w = float3(
            saturate(1.25f - 2.0f * s),
            saturate(1.05f - abs(sp)),
            saturate(2.0f * s - 0.75f)
        ) + 0.14f;

        sum += pip_prev_sample0(suv).rgb * w;
        wsum += w;
    }

    return sum / wsum;
}

// Helper: hue-preserving specular response capped to passive reflectance ceiling
// Mirrors 3dss_reticle.ps pip_mirror_response.
float3 pip_mirror_response(float3 c)
{
    float lmax = max(c.r, max(c.g, c.b));
    float lmin = min(c.r, min(c.g, c.b));
    float chroma = lmax - lmin;
    float hi = pow(saturate(lmax * 1.15f - 0.06f), 1.25f);
    float col_boost = 1.0f + chroma * 0.90f;
    float luma_avg = dot(c, float3(0.299f, 0.587f, 0.114f));
    float3 c_vivid = max(0.0f, lerp(luma_avg.xxx, c, 1.25f));
    float3 raw = c_vivid * (hi * col_boost);
    float peak = max(raw.r, max(raw.g, max(raw.b, 1e-4f)));
    return raw * min(1.0f, 1.05f / peak);
}

// Energy-conserving curved cylindrical-mirror reflection along beveled glass edge & inner tube wall
// Mirrors 3dss_reticle.ps pip_tube_wall_reflection (each tap routed through pip_prev_sample0 for half-texel clamp).
float4 pip_tube_wall_reflection(float2 back_tc, float lg_r, float r_norm, float2 dir, float2 v_tan_xy, float uv_scale, float2 a, float2 b, float det)
{
    float r_start = clamp(PIP_MIRROR_START, 0.65f, 0.94f);
    float t = saturate((r_norm - r_start) / max(1.0f - r_start, 1e-4f));

    const float r_max = 0.93f;
    float r_src = r_max * pow(max(1.0f - t, 0.0f), PIP_MIRROR_POWER);

    float grazing = 0.025f + 0.975f * pow(saturate(r_src / r_max), PIP_MIRROR_BAFFLE_FALLOFF);
    float rim_env = smoothstep(0.0f, 0.55f, t) * (1.0f - smoothstep(0.86f, 1.0f, t));
    float fresnel_w = saturate(grazing * rim_env * PIP_TUBE_REFL_STRENGTH * lerp(0.75f, PIP_TUBE_RIM_CRISP, smoothstep(0.45f, 0.85f, t)));

    float2 dir_par_raw = dir + clamp(v_tan_xy * 0.20f, float2(-0.16f, -0.16f), float2(0.16f, 0.16f));
    float dp_sq = dot(dir_par_raw, dir_par_raw);
    float2 dir_par = (dp_sq > 1e-36f) ? (dir_par_raw * rsqrt(dp_sq)) : float2(1.0f, 0.0f);
    float2 tang_par = float2(-dir_par.y, dir_par.x);
    float2 cur_dtc = dir * lg_r;
    float2 px_scale = screen_res.zw * uv_scale;

    const float rad_offs[3]  = { -1.0f, 0.0f, 1.0f };
    const float rad_ws[3]    = { 0.55f, 1.0f, 0.55f };
    const float tang_offs[5] = { -1.0f, -0.5f, 0.0f, 0.5f, 1.0f };
    const float tang_ws[5]   = { 0.35f, 0.80f, 1.0f, 0.80f, 0.35f };

    float3 refl_accum = float3(0.0f, 0.0f, 0.0f);
    float w_total = 0.0f;

    [unroll] for (int ri = 0; ri < 3; ++ri)
    {
        float r_tap = clamp(r_src + rad_offs[ri] * PIP_MIRROR_ROUGH_RAD, 0.0f, 0.96f);
        float rw = rad_ws[ri];

        [unroll] for (int ti = 0; ti < 5; ++ti)
        {
            float2 pt_norm = dir_par * r_tap + tang_par * (tang_offs[ti] * PIP_MIRROR_ROUGH_TANG);
            float2 dtc = pt_norm * 0.5f - cur_dtc;
            float2 suv = clamp(back_tc + lg_pixels(dtc, a, b, det) * px_scale, float2(0.002f, 0.002f), float2(0.998f, 0.998f));

#ifdef R5_LENS_DISPLAY
            float3 g = pip_mirror_response(r5ScopeDisplay(pip_prev_sample0(suv).rgb));
#else
            float3 g = pip_mirror_response(pip_prev_sample0(suv).rgb);
#endif
            float w = rw * tang_ws[ti];
            refl_accum += g * w;
            w_total += w;
        }
    }

    float3 refl_col = refl_accum / max(w_total, 1e-4f);
    return float4(refl_col, fresnel_w);
}
)"
R"(

// Mirrors 3dss_reticle.ps render_pip_bezel using view-space TBN/view vector
// (world eye_position / L_sun_dir_w are not yet exported in ReticleConstants).
float4 render_pip_bezel(float2 tc_mesh, float r_mesh, float glass_lim, float outer_lim,
                        float aa, float3x3 TBNv_inv, float3 v_pos,
                        float2 screen_tc, float2 m_a, float2 m_b)
{
    float K = (s3ds_pip_params.y > 0.5f && s3ds_pip_params.w > 1.001f) ? s3ds_pip_params.w : 1.0f;
    float hard_t = saturate((K - 1.35f) / 0.15f);

    float t = saturate((r_mesh - glass_lim) / max(outer_lim - glass_lim, 1e-4f));

    float hard_alpha = 1.0f - smoothstep(outer_lim - aa * 1.2f, outer_lim + aa * 0.4f, r_mesh);
    float soft_alpha = 1.0f - smoothstep(0.55f, 1.0f, t);
    float outer_alpha = lerp(soft_alpha, hard_alpha, hard_t);
    if (outer_alpha <= 0.001f)
        discard;

    float2 dir = (tc_mesh - 0.5f) / max(r_mesh, 1e-5f);

    float slope = 0.0f;
    if (t < 0.28f)
        slope = -0.55f * (1.0f - t / 0.28f);
    else if (t > 0.76f)
        slope = 0.65f * ((t - 0.76f) / 0.24f) * hard_t;

    float grain = frac(sin(dot(floor(tc_mesh * 420.0f), float2(12.9898f, 78.233f))) * 43758.5453f) - 0.5f;
    float3 n_tan = normalize(float3(dir * slope, 1.0f));
    float3 v_nrm_raw = float3(dot(n_tan, TBNv_inv[0]), dot(n_tan, TBNv_inv[1]), dot(n_tan, TBNv_inv[2]));
    float v_nrm_sq = dot(v_nrm_raw, v_nrm_raw);
    float3 v_nrm = (v_nrm_sq > 1e-36f) ? (v_nrm_raw * rsqrt(v_nrm_sq)) : float3(0.0f, 0.0f, -1.0f);
    float v_pos_sq = dot(v_pos, v_pos);
    float3 Vv = (v_pos_sq > 1e-36f) ? (-v_pos * rsqrt(v_pos_sq)) : float3(0.0f, 0.0f, -1.0f);
#ifdef R5_LENS_DISPLAY
    // R4's render_pip_bezel: world normal, sun half-vector and world up.
    float3 w_nrm = normalize(float3(n_tan.x * r5_w_T + n_tan.y * r5_w_B + n_tan.z * r5_w_N));
    float3 Vw = normalize(r5_domain.yzw - r5_w_P);
    float3 Lw = normalize(-r5_sun_w.xyz);
    float3 Hw = normalize(Vw + Lw);
    float ndl = saturate(dot(w_nrm, Lw));
    float ndh = saturate(dot(w_nrm, Hw));
    float up = saturate(w_nrm.y * 0.5f + 0.5f);
#else
    float ndh = saturate(dot(v_nrm, Vv));
    float up = saturate(v_nrm.y * 0.5f + 0.5f);
#endif

    float inner_crevice = smoothstep(0.0f, 0.18f, t);
    float outer_roll = 1.0f - 0.35f * hard_t * smoothstep(0.74f, 1.0f, t);
    float edge_catch = hard_t * smoothstep(0.16f, 0.24f, t) * (1.0f - smoothstep(0.24f, 0.34f, t)) * (0.35f + 0.65f * saturate(dot(dir, float2(-0.6f, -0.8f))));

    float3 ref_col = sample_real_housing_light(screen_tc, tc_mesh, r_mesh, outer_lim, m_a, m_b);
    float matte_scale = lerp(0.85f, 1.05f, hard_t) * (1.0f + grain * 0.14f) * lerp(0.55f, 1.0f, inner_crevice) * outer_roll;
    float relief = lerp(0.78f, 1.15f, up);
#ifdef R5_LENS_DISPLAY
    relief *= 0.88f + 0.24f * ndl;
#endif
    float spec_mod = (pow(ndh, 24.0f) * lerp(0.08f, 0.25f, hard_t) + edge_catch * 0.35f) * inner_crevice * outer_roll;

    float3 col = ref_col * (matte_scale * relief + spec_mod);
#ifdef R5_LENS_DISPLAY
    r5_bezel_factor = matte_scale * relief + spec_mod;
#endif
    return float4(col, outer_alpha);
}

float4 sample_shadow(float2 tc, float shadow_width)
{
    float a = smoothstep(0.5f - shadow_width, 0.5f, distance(tc, float2(0.5f, 0.5f)));
    return float4(0.0f, 0.0f, 0.0f, a);
}

float4 sample_zoom_switch_shadow(float2 tc, float min_zoom, float max_zoom, float fov)
{
    float shift = smoothstep(min_zoom, max_zoom, fov);
    float a = smoothstep(1.0f - 0.1f, 1.0f, distance(tc, float2(0.5f + shift * 3.0f, 0.5f)));
    float b = smoothstep(1.0f - 0.4f, 1.0f, distance(tc, float2(-2.5f + shift * 3.0f, 0.5f)));
    return float4(0.0f, 0.0f, 0.0f, a * b);
}

float2 project_uv(float2 tc, float2 tangent, float dist, float size)
{
    float safeSize = max(size, 1e-4f);
    float2 parallax_tc = tc - tangent * dist;
    parallax_tc.x = (parallax_tc.x + (safeSize - 1.0f) * 0.5f) / safeSize;
    parallax_tc.y = (parallax_tc.y + (safeSize - 1.0f) * 0.5f) / safeSize;
    return parallax_tc;
}

float2 fisheye_shift(float2 uv, float progress, float2 center)
{
    uv -= center;
    float pSum = uv.x * uv.x + uv.y * uv.y;
    float multiplier = 10.0f * (1.0f - progress);
    float strength = 1.0f - multiplier * pSum;
    uv *= strength;
    uv += center;
    return uv;
}

float2 fisheye(float2 tc, float2 tangent)
{
    float fish_power = 1.0f + (-0.3f) * length(tangent);
    float2 fished = fisheye_shift(tc, fish_power, project_uv(float2(0.5f, 0.5f), tangent, 2.0f, 1.0f));
    return fished - tc;
}

float4 rgba_blend(float4 b, float4 a)
{
    float na = a.a + b.a * (1.0f - a.a);
    float3 nc = na > 0.0f ? (a.rgb * a.a + b.rgb * b.a * (1.0f - a.a)) / na : float3(0.0f, 0.0f, 0.0f);
    return float4(nc, na);
}

float lens_circle_mask(float2 pixelXy)
{
    if (misc_params.y < 0.5f)
        return 1.0f;
    float aspect = screen_res.x * screen_res.w;
    float nx = (pixelXy.x * screen_res.z - lens_circle.x) * aspect + lens_circle.x;
    float ny = pixelXy.y * screen_res.w;
    float d = length(float2(nx - lens_circle.x, ny - lens_circle.y));
    float radius = lens_circle.z;
    float feather = lens_circle.w;
    if (feather <= 0.0f)
        return d <= radius ? 1.0f : 0.0f;
    return saturate((radius - d) / feather + 0.5f);
}
)"
R"(
#if defined(OGSR_RETICLE_PSO_PUPIL) && defined(OGSR_RETICLE_LENS_MRT)
#error The active PSO pupil is composited into SV_Target0.
#endif
#ifdef OGSR_RETICLE_PSO_PUPIL
#define PIP_PUPIL_RINGS 5.0f
#define PIP_PUPIL_RING_LIGHT 0.70f
#define PIP_SCOPE_TRANSMISSION 0.90f

float pso_pupil_depth(float2 q, float2 s)
{
    float ss = dot(s, s);
    if (ss < 1e-6f)
        return 1.0f;
    float qs = dot(q, s);
    return (qs + sqrt(max(qs * qs + ss * (1.0f - dot(q, q)), 0.0f))) / ss;
}

float pso_pupil_alpha(float2 q)
{
    float x = saturate((length(q - pip_eyecup_p.xy) - 1.0f) / max(pip_eyecup_p.w, 1e-3f));
    return x * x * x * (x * (x * 6.0f - 15.0f) + 10.0f);
}

float3 pso_pupil_wall(float t, float ring_fw, float up, float3 ref_col, float3 img_col)
{
    float f = frac(t * PIP_PUPIL_RINGS);
    float aa = saturate(1.25f - ring_fw * 1.1f);
    float w0 = 0.08f + ring_fw;
    float lip = smoothstep(0.0f, w0, f) * (1.0f - smoothstep(w0 + 0.05f, w0 + 0.30f, f));
    float groove = 1.0f - 0.5f * smoothstep(0.30f, 0.95f, f);
    float depth = lerp(1.0f, 0.28f, t);
    float base = (0.12f + 0.14f * up) * depth * lerp(0.78f, groove, aa);
    return ref_col * (base + PIP_PUPIL_RING_LIGHT * lip * aa * depth * (0.55f + 0.45f * up))
        + img_col * (0.10f * t * t * t);
}

// BlackandWhite from nv_utils.h, as used for the PSO blue bound shadow.
float pso_hue_weight(float hue, float center)
{
    float x = max(1.0f - abs((hue - center) * 6.0f), 0.0f);
    float s = sign(x - 0.5f);
    float o = (1.0f + s) * 0.5f;
    float u = 2.0f * (o - s * x);
    float u2 = u * u;
    return o - 0.5f * s * u2 * u2;
}

float pso_bound_luma(float3 col)
{
    col = max(saturate(col), 1e-6f);
    float4 p = (col.g < col.b) ? float4(col.bg, -1.0f, 2.0f / 3.0f) : float4(col.gb, 0.0f, -1.0f / 3.0f);
    float4 q = (col.r < p.x) ? float4(p.xyw, col.r) : float4(col.r, p.yzx);
    float chroma = q.x - min(q.w, q.y);
    float hue = abs((q.w - q.y) / (6.0f * chroma + 1e-6f) + q.z);
    float light = q.x - chroma * 0.5f;
    float sat = chroma / (1.0f - abs(light * 2.0f - 1.0f) + 1e-6f);
    float weight = -0.4f * (pso_hue_weight(hue, 0.0f) + pso_hue_weight(hue, 1.0f))
        + 2.000001f * pso_hue_weight(hue, 0.166667f) + 3.0f * pso_hue_weight(hue, 0.333333f)
        - 0.6f * pso_hue_weight(hue, 0.666667f) - 0.2f * pso_hue_weight(hue, 0.833333f);
    return saturate(light + light * weight * (sat * (1.0f - sat) + sat) * (1.0f - light));
}
#endif

#ifdef OGSR_RETICLE_LENS_MRT
float4 PSMainLayers(PSInput I, out float4 backLayer : SV_Target1,
                    out float4 scope1Layer : SV_Target2, out float4 scope2Layer : SV_Target3) : SV_Target0
#else
float4 PSMain(PSInput I) : SV_Target0
#endif
{
#ifdef OGSR_RETICLE_LENS_MRT
    // Early returns keep the side targets zero until the glass layers are written.
    backLayer = float4(0.0f, 0.0f, 0.0f, 0.0f);
    scope1Layer = float4(0.0f, 0.0f, 0.0f, 0.0f);
    scope2Layer = float4(0.0f, 0.0f, 0.0f, 0.0f);
#endif

#ifdef R5_LENS_DISPLAY
    r5_w_P = I.w_P;
    r5_w_T = I.w_T;
    r5_w_B = I.w_B;
    r5_w_N = I.w_N;
#endif

    // Compute derivatives in uniform control flow before any discard/early-return.
    float2 body_dx = ddx(I.tc0);
    float2 body_dy = ddy(I.tc0);
    float3 vP_dx = ddx(I.v_P);
    float3 vP_dy = ddy(I.v_P);
    float r_mesh = length(I.tc0 - 0.5f);
    float seam_aa = max(fwidth(r_mesh), 0.0005f);
    const float outer_lim = 0.48f;
#ifdef OGSR_RETICLE_PSO_PUPIL
    bool pso_pupil = misc_params2.z > 0.5f && misc_params2.w > 1.001f &&
        s3ds_pip_params.y > 0.5f && s3ds_pip_params.w > 1.001f && pip_eyecup_p.z > 0.5f;
    float2 pso_lens_tc = (I.tc0 - 0.5f) * (0.5f / outer_lim) + 0.5f;
    float2 pupil_q = (pso_lens_tc - 0.5f) * 2.0f;
    float pupil_t = pso_pupil ? pso_pupil_depth(pupil_q, pip_eyecup_p.xy) : 1.0f;
    float pupil_ring_fw = fwidth(saturate(pupil_t) * PIP_PUPIL_RINGS);
#endif

    // Marked scope-body triangles (3dss_reticle.ps)
    if (I.tc0.x > 1.5f)
    {
        if (s3ds_pip_params.x > 0.5f)
            discard;
        if (misc_params.w > 0.5f)
            return t_base.SampleGrad(smp_base, I.tc0 - float2(2.0f, 0.0f), body_dx, body_dy);
        discard;
    }

    // Wrong-mask control gate: active only when explicit -lwm control is set
    // (misc_params.y > 0.5). Normal generic path leaves actual mesh authoritative.
    float lmask = lens_circle_mask(I.hpos.xy);
    if (lmask <= 0.001f)
        discard;

    float2 screen_tc = I.hpos.xy * screen_res.zw;

    // PiP enlarged lens + bezel rim mapping (3dss_reticle.ps)
    float pip_lens_scale = (s3ds_pip_params.y > 0.5f && s3ds_pip_params.w > 1.001f) ? s3ds_pip_params.w : 1.0f;
    float2 lens_tc = I.tc0;
    float glass_lim = 0.5f;
    float lens_uv_scale = 1.0f;
    float bezel_blend = 0.0f;
    float4 bezel_col = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float3x3 TBNv_inv = transpose(float3x3(I.v_T, I.v_B, I.v_N));

#ifdef OGSR_RETICLE_PSO_PUPIL
    if (pso_pupil)
    {
        // The real eyecup owns the rim. Pupil mode removes the recessed funnel.
        glass_lim = outer_lim;
        lens_uv_scale = 0.5f / glass_lim;
        lens_tc = pso_lens_tc;
        lmask *= 1.0f - smoothstep(outer_lim, outer_lim + 1.5f * seam_aa, r_mesh);
        if (lmask <= 0.0f)
            discard;
    }
    else
#endif
    if (pip_lens_scale > 1.001f)
    {
        float rim_t = saturate((pip_lens_scale - 1.0f) / 0.12f);
        float hard_t = saturate((pip_lens_scale - 1.35f) / 0.15f);
        float bezel_extra = (0.09f + 0.04f * hard_t) * rim_t;
        glass_lim = outer_lim / (1.0f + bezel_extra);
        lens_uv_scale = 0.5f / glass_lim;
        lens_tc = (I.tc0 - 0.5f) * lens_uv_scale + 0.5f;

        if (r_mesh > glass_lim - seam_aa)
        {
            bezel_col = render_pip_bezel(I.tc0, r_mesh, glass_lim, outer_lim,
                                         seam_aa, TBNv_inv, I.v_P,
                                         screen_tc, body_dx, body_dy);
            bezel_blend = smoothstep(glass_lim - seam_aa, glass_lim + seam_aa, r_mesh);
            if (bezel_blend >= 0.999f)
            {
#ifdef R5_LENS_DISPLAY
                // Grade composites the housing (back.a = alpha / 2). A partial
                // edge leaves Scene untouched underneath.
                const float alpha = bezel_col.a * lmask;
                backLayer = float4(r5_bezel_sample, 0.5f * alpha);
                scope1Layer = float4(r5_bezel_factor, 1.0f, 0.0f, 0.0f);
                return float4(bezel_col.rgb, alpha >= 0.999f ? alpha : 0.0f);
#else
                return float4(bezel_col.rgb, bezel_col.a * lmask);
#endif
            }
        }
    }

    float RETICLE_SIZE = s3ds_param_1.x;
    float EYE_RELIEF = s3ds_param_1.y;
    float EXIT_PUPIL = s3ds_param_1.z;
    int FFP = (int)s3ds_param_1.w;

    float MIN_ZOOM_FOV = m_hud_params.w * 0.75f;
    float MAX_ZOOM_FOV = m_hud_params.y * 0.75f;
    int MIN_ZOOM_1X = (int)s3ds_param_2.z;
    float ZOOM_FACTOR = s3ds_param_2.w;

    int RETICLE_TYPE = (int)s3ds_param_3.y;
    float CHROMA_POWER = s3ds_param_3.w;

    float3 LENS_COLOR = s3ds_param_4.xyz;
    int SETTINGS = (int)s3ds_param_4.w;

    float fov = max(misc_params.x, 1.0f);
    float IMAGE_PROJECT = 0.8f * ZOOM_FACTOR - 0.8f;
    float IMAGE_SIZE = 0.2f * ZOOM_FACTOR + 0.8f;
    float RETICLE_PROJECT = 10.0f;
    float SHADOW_WIDTH = 0.15f;

    float orig_reticle_size = RETICLE_SIZE;
    float orig_eye_relief = EYE_RELIEF;

    // Self-calibration from real view-space derivatives (3dss_reticle.ps)
    float2 lg_a = body_dx * lens_uv_scale;
    float2 lg_b = body_dy * lens_uv_scale;
    float lg_det = lg_a.x * lg_b.y - lg_b.x * lg_a.y;
    float2 lg_d = lens_tc - 0.5f;
    float lg_r = length(lg_d);
    float2 lg_dir = lg_d / max(lg_r, 0.00001f);
    float pip_ret_off_scale = 1.0f;
    if (s3ds_pip_params.y > 0.5f && abs(lg_det) > 1e-14f && EYE_RELIEF > 0.1f)
    {
        float area_v = length(cross(vP_dx, vP_dy));
        if (area_v > 1e-14f && I.v_P.z > 0.01f)
        {
            float lens_diam = sqrt(area_v / abs(lg_det));
            float er_real = I.v_P.z / max(lens_diam, 1e-4f);
            float kz_real = clamp(er_real / EYE_RELIEF, 0.08f, 4.0f);
            float s_old = RETICLE_SIZE;
            if (s_old > 1.0f)
            {
                RETICLE_SIZE = pip_lens_scale + (s_old - 1.0f) / kz_real;
                pip_ret_off_scale = s_old / max(RETICLE_SIZE, 1e-4f);
            }
            EYE_RELIEF = er_real;
        }
    }

    float3x3 TBN = cotangent_frame_dd(I.v_N, vP_dx, vP_dy, lg_a, lg_b);
    float3 V_tangent_raw = float3(dot(-I.v_P, TBN[0]), dot(-I.v_P, TBN[1]), dot(-I.v_P, TBN[2]));
    float vt_sq = dot(V_tangent_raw, V_tangent_raw);
    float3 V_tangent = (vt_sq > 1e-36f) ? (V_tangent_raw * rsqrt(vt_sq)) : float3(0.0f, 0.0f, 1.0f);

    float current_zoom = MIN_ZOOM_FOV > 0.0f ? max(MIN_ZOOM_FOV / fov, 1.0f) : 1.0f;
    float zoom_part = 0.0f;
    if (MAX_ZOOM_FOV != MIN_ZOOM_FOV)
        zoom_part = max(0.0f, (fov - MIN_ZOOM_FOV) / (MAX_ZOOM_FOV - MIN_ZOOM_FOV));

    if (MIN_ZOOM_1X != 0)
    {
        IMAGE_PROJECT *= zoom_part;
        IMAGE_SIZE = 1.0f + (IMAGE_SIZE - 1.0f) * zoom_part;
    }

    if (!SETTING(SETTINGS, ST_CHROMATISM))
        CHROMA_POWER = 0.0f;

    // Reticle mark UVs (3dss_reticle.ps)
    float2 reticle_lens_tc;
    float2 reticle_tc;
    if (s3ds_pip_params.y > 0.5f)
    {
        float rigid_scale = clamp(orig_reticle_size / (1.0f + RETICLE_PROJECT / max(orig_eye_relief, 0.1f)), 0.5f, 2.5f);
        float zoom_scale = (FFP != 0 || RETICLE_TYPE == RT_GIPERON) ? current_zoom : 1.0f;
        reticle_lens_tc = (lens_tc - 0.5f) / rigid_scale + 0.5f;
        reticle_tc = (lens_tc - 0.5f) / (rigid_scale * zoom_scale) + 0.5f;
    }
    else
    {
        float2 ret_base_tc = 0.5f + pip_lens_scale * (lens_tc - 0.5f);
        float2 fish = fisheye(lens_tc, V_tangent.xy) / max(current_zoom, 1e-4f);
        reticle_lens_tc = project_uv(ret_base_tc, V_tangent.xy, RETICLE_PROJECT, RETICLE_SIZE) + fish;
        float rSize = RETICLE_SIZE * ((FFP != 0 || RETICLE_TYPE == RT_GIPERON) ? current_zoom : 1.0f);
        reticle_tc = project_uv(ret_base_tc, V_tangent.xy, RETICLE_PROJECT, rSize) + fish;
        float ro_qx = floor(mark_number.w / 4096.0f);
        float ro_qy = mark_number.w - ro_qx * 4096.0f;
        float2 reticle_offset = mark_number.w > 0.0f ? (float2(ro_qx, ro_qy) / 4095.0f * 0.2f - 0.1f) : float2(0.0f, 0.0f);
        reticle_tc -= reticle_offset * pip_ret_off_scale;
    }

    float4 mark_texture = float4(0.0f, 0.0f, 0.0f, 0.0f);
    if (misc_params.w > 0.5f &&
        reticle_tc.x >= 0.0f && reticle_tc.x <= 1.0f &&
        reticle_tc.y >= 0.0f && reticle_tc.y <= 1.0f)
    {
        mark_texture = t_base.Sample(smp_base, clamp(reticle_tc, 0.0f, 1.0f));
    }

    float4 giperon_sfp = float4(0.0f, 0.0f, 0.0f, 0.0f);
    if (misc_params.w > 0.5f && RETICLE_TYPE == RT_GIPERON)
    {
        mark_texture = mark_texture.rrrr;
        float finder = t_base.Sample(smp_base, clamp(reticle_lens_tc, 0.0f, 1.0f)).g;
        float shift_3x = 0.053f;
        float angle = -PI * (zoom_part + shift_3x) / (1.0f + shift_3x);
        float2 tc = reticle_lens_tc - 0.5f;
        tc = float2(tc.x * cos(angle) - tc.y * sin(angle), tc.x * sin(angle) + tc.y * cos(angle)) + 0.5f;
        float2 gip_tc = (s3ds_pip_params.y > 0.5f) ? tc : (tc + fisheye(lens_tc, V_tangent.xy));
        float numbers = t_base.Sample(smp_base, clamp(gip_tc, 0.0f, 1.0f)).b;
        giperon_sfp = float4(0.0f, 0.0f, 0.0f, max(finder, numbers));
    }

    if (RETICLE_TYPE == RT_ACOG)
    {
        float3 black = float3(0.0f, 0.0f, 0.0f);
        float3 text = float3(0.3f, 0.3f, 0.3f);
        float tritium_lum = 0.2f;
        mark_texture = rgba_blend(
            rgba_blend(float4(black, mark_texture.r), float4(mark_color.rgb * max(tritium_lum, 1.0f), mark_texture.g)),
            float4(text, mark_texture.b));
    }
    if (RETICLE_TYPE == RT_LED || RETICLE_TYPE == RT_GIPERON)
    {
        mark_texture = float4(mark_color.rgb, mark_texture.a);
        giperon_sfp = float4(mark_color.rgb, giperon_sfp.a);
    }
    if (RETICLE_TYPE == RT_SPECTER)
    {
        float3 black = float3(0.0f, 0.0f, 0.0f);
        float4 light = float4(0.0f, 0.0f, 0.0f, 0.0f);
        if (mark_number.x == 1.0f)
            light = float4(mark_color.rgb, mark_texture.g);
        if (mark_number.x == 2.0f)
            light = float4(mark_color.rgb, mark_texture.b);
        mark_texture = rgba_blend(float4(black, mark_texture.r), light);
    }
    if (RETICLE_TYPE == RT_LED_MASKED)
    {
        float3 black = float3(0.0f, 0.0f, 0.0f);
        mark_texture = rgba_blend(float4(black, mark_texture.r), float4(mark_color.rgb, mark_texture.g));
    }
    if (!SETTING(SETTINGS, ST_SEE_THROUGH))
    {
        mark_texture.rgb *= m_hud_params.x;
        giperon_sfp.rgb *= m_hud_params.x;
    }

    float4 zoom_switch_shadow = float4(0.0f, 0.0f, 0.0f, 0.0f);
    if (RETICLE_TYPE == RT_SPECTER)
        zoom_switch_shadow = sample_zoom_switch_shadow(reticle_lens_tc, MIN_ZOOM_FOV, MAX_ZOOM_FOV, fov);

    // Sight bound mask (anchored to physical glass edge in PiP mode)
    float2 bound_tc = (s3ds_pip_params.y > 0.5f) ? lens_tc : reticle_lens_tc;
    float4 mark_shadow = sample_shadow(bound_tc, 0.01f);
    float4 mark_shadow_blue = sample_shadow(bound_tc, CHROMA_POWER * 0.5f);
    mark_shadow_blue.rgb = float3(0.1f, 0.1f, 0.65f);
    if (RETICLE_TYPE == RT_SCREEN)
    {
        if (reticle_lens_tc.y < 0.0f || reticle_lens_tc.y > 1.0f || reticle_lens_tc.x < 0.0f || reticle_lens_tc.x > 1.0f)
            mark_shadow = float4(0.0f, 0.0f, 0.0f, 1.0f);
        else
            mark_shadow = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    // Exit pupil parallax shadow (3dss_reticle.ps)
    float pupil_size = EXIT_PUPIL * (SETTING(SETTINGS, ST_SEE_THROUGH) ? 1.0f : m_hud_params.x);
    float2 exit_pupil_tc = project_uv(lens_tc, V_tangent.xy, -EYE_RELIEF, pupil_size);
    float4 shadow_texture = sample_shadow(exit_pupil_tc, SHADOW_WIDTH + 0.02f * (current_zoom - 1.0f));
    if (!SETTING(SETTINGS, ST_PARALLAX_SHADOW))
        shadow_texture *= 1.0f - m_hud_params.x;
#ifdef OGSR_RETICLE_PSO_PUPIL
    if (pso_pupil)
        shadow_texture = 0.0f;
#endif

    // LED-illuminated inside walls (3dss_reticle.ps:800-805)
    float4 inside = float4(0.0f, 0.0f, 0.0f, 0.0f);
    if (misc_params2.x > 0.5f &&
        !(RETICLE_TYPE == RT_SCREEN || RETICLE_TYPE == RT_SPECTER || RETICLE_TYPE == RT_ACOG || FFP != 0))
    {
        float2 inside_tc = clamp((reticle_lens_tc - 0.5f) * 0.62f + 0.5f, 0.0f, 1.0f);
        float4 inside_tex = t_inside.Sample(smp_base, inside_tc);
        inside = float4(mark_color.rgb * inside_tex.r, inside_tex.a);
    }
)"
R"(
    // Back image from resolved scope target (half-texel clamp when active)
    float3 back = float3(0.0f, 0.0f, 0.0f);
    bool trace_bevel = misc_params2.y > 0.5f && misc_params2.y < 1.5f;
    bool trace_fold = misc_params2.y > 1.5f && misc_params2.y < 2.5f;
    bool trace_layers = false;
    float trace_radius = -1.0f;
    float3 back_no_bevel = 0.0f;
    if (misc_params.z > 0.5f)
    {
        float zoom = lerp(1.0f, IMAGE_SIZE, m_hud_params.x);
        float shift = lerp(0.0f, IMAGE_PROJECT, m_hud_params.x);
        if (s3ds_pip_params.y > 1.5f)
        {
            zoom = 1.0f;
            shift = 0.0f;
        }
        float2 scope_tc = (1.0f / max(zoom, 0.01f)) * (screen_tc - 0.5f) + 0.5f;
        float2 vt_scaled = V_tangent.xy;
        vt_scaled.x = vt_scaled.x * screen_res.z * screen_res.y;
        scope_tc += vt_scaled * shift;
        float pip_res_scale = (s3ds_pip_params.y > 0.5f && s3ds_pip_params.z > 0.1f) ? s3ds_pip_params.z : 1.0f;
        scope_tc = (scope_tc - 0.5f) * pip_res_scale + 0.5f;

        if (RETICLE_TYPE == RT_SPECTER)
        {
            float smooth_zoom_part = smoothstep(0.0f, 1.0f, zoom_part);
            if (distance(lens_tc, float2(0.5f + smooth_zoom_part * 3.0f, 0.5f)) <= 1.0f)
                scope_tc.x -= 0.2f * smooth_zoom_part * pip_res_scale;
            if (distance(lens_tc, float2(-2.5f + smooth_zoom_part * 3.0f, 0.5f)) <= 1.0f)
                scope_tc.x += 0.2f * (1.0f - smooth_zoom_part) * pip_res_scale;
        }
        bool blur = SETTING(SETTINGS, ST_NVG_BLUR) || m_hud_params.x == 0.0f;
        if (s3ds_pip_params.y > 0.5f && !blur && abs(lg_det) > 1e-14f)
        {
            float r_norm = saturate(lg_r * 2.0f);
            if (trace_bevel)
                trace_radius = r_norm;
            trace_layers = misc_params2.y > 2.5f && bezel_blend <= 0.001f;
            float uv_scale = pip_res_scale / max(zoom, 0.01f);
            // s_tonemap / current_lum() is not bound in this slice; use floor of (0.35 + 0.65 * lum).
            float lum = 0.0f;

            if (r_norm > PIP_GLASS_START)
            {
                // Thick curved meniscus + fold-over wrap with spectral RGB dispersion
                back = pip_thick_glass_sample(scope_tc, r_norm, lg_dir, uv_scale, lg_a, lg_b, lg_det);
#ifdef R5_LENS_DISPLAY
                back = r5ScopeDisplay(back);
#endif

                // Subtle physical glass-thickness darkening & glossy caustic highlight near the outer bevel
                float u_edge = saturate((r_norm - PIP_GLASS_START) / max(1.0f - PIP_GLASS_START, 1e-4f));
                float fold_shadow = 1.0f - PIP_GLASS_EDGE_DARK * pow(u_edge, 2.4f);
                float lg_ang = dot(lg_dir, float2(-0.6f, -0.8f));
                float bevel_spec = smoothstep(0.89f, 0.965f, r_norm) * (1.0f - smoothstep(0.98f, 1.0f, r_norm))
                                 * (0.18f + 0.52f * pow(saturate(lg_ang), 2.0f) + 0.30f * pow(saturate(-lg_ang), 3.0f));

                if (trace_fold)
                {
                    float3 mean_rgb = float3(1.0f, 1.0f, 1.0f) / 3.0f;
                    float sampled_mean = dot(back, mean_rgb);
                    return float4(bezel_blend > 0.001f ? -3.0f : -2.0f, sampled_mean,
                                  dot(back * fold_shadow, mean_rgb), 1.0f);
                }
                if (trace_bevel)
                    back_no_bevel = back * fold_shadow;
                back = back * fold_shadow + float3(0.06f, 0.065f, 0.07f) * bevel_spec * (0.35f + 0.65f * lum);
            }
            else
            {
                // Flat, razor-sharp optical center
                back = pip_prev_sample(scope_tc).rgb;
#ifdef R5_LENS_DISPLAY
                back = r5ScopeDisplay(back);
#endif
                if (trace_fold)
                {
                    float sampled_mean = dot(back, float3(1.0f, 1.0f, 1.0f) / 3.0f);
                    return float4(bezel_blend > 0.001f ? -3.0f : -2.0f, sampled_mean, sampled_mean, 1.0f);
                }
                if (trace_bevel)
                    back_no_bevel = back;
            }

            // Energy-conserving inner tube wall reflection (zero o-ring on bright uniform sky, vivid arcs on dark rims/night)
            if (r_norm > PIP_MIRROR_START)
            {
                // R4 aspect-corrects the view tangent before offsetting the tube reflection taps.
                float4 tube_refl = pip_tube_wall_reflection(scope_tc, lg_r, r_norm, lg_dir, vt_scaled, uv_scale, lg_a, lg_b, lg_det);
                float u_r = saturate((r_norm - PIP_GLASS_START) / max(1.0f - PIP_GLASS_START, 1e-4f));
                float rim_att = 1.0f - PIP_GLASS_EDGE_DARK * pow(u_r, 2.4f);
                float3 refl_target = tube_refl.rgb * (0.86f * rim_att);
                back += max(0.0f, refl_target - back) * tube_refl.a;
                if (trace_bevel)
                    back_no_bevel += max(0.0f, refl_target - back_no_bevel) * tube_refl.a;
            }
        }
        else
        {
            back = pip_prev_sample(scope_tc).rgb;
#ifdef R5_LENS_DISPLAY
            back = r5ScopeDisplay(back);
#endif
        }
        float lensLuma = (LENS_COLOR.x + LENS_COLOR.y + LENS_COLOR.z);
#ifdef OGSR_RETICLE_PSO_PUPIL
        if (pso_pupil)
        {
            // R4 applies the gamma-encoded transmission to its display-referred scope image.
            back *= LENS_COLOR * PIP_SCOPE_TRANSMISSION;
        }
        else
#endif
        if (lensLuma > 1e-4f)
        {
            back *= LENS_COLOR;
            if (trace_radius >= 0.0f)
                back_no_bevel *= LENS_COLOR;
        }
#ifdef R5_LENS_DISPLAY
        back = r5ToLinear(back);
#endif
    }
    else
    {
        back = t_scene.SampleLevel(smp_rtlinear, saturate(screen_tc), 0.0f).rgb;
    }

    // Vignette
    float4 vignette = float4(0.0f, 0.0f, 0.0f, smoothstep(0.4f, 2.0f, 2.0f * length(lens_tc - float2(0.5f, 0.5f))));

    float4 final_scope_1 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    if (RETICLE_TYPE != RT_SCREEN)
    {
        float bw = dot(back, float3(0.299f, 0.587f, 0.114f));
#ifdef OGSR_RETICLE_PSO_PUPIL
        if (pso_pupil)
            bw = pso_bound_luma(back);
#endif
        float4 blue_shadow = mark_shadow_blue;
        blue_shadow.w *= saturate(bw);
        final_scope_1 = rgba_blend(final_scope_1, blue_shadow);
    }
    final_scope_1 = rgba_blend(final_scope_1, vignette);

    float4 final_scope_2 = float4(0.0f, 0.0f, 0.0f, 0.0f);
    if (s3ds_pip_params.y > 0.5f)
    {
        if (RETICLE_TYPE != RT_ADDITIVE)
            final_scope_2 = rgba_blend(final_scope_2, mark_texture);
        if (RETICLE_TYPE == RT_GIPERON)
            final_scope_2 = rgba_blend(final_scope_2, giperon_sfp);
        final_scope_2 = rgba_blend(final_scope_2, mark_shadow);
        final_scope_2 = rgba_blend(final_scope_2, inside);
        if (RETICLE_TYPE != RT_SCREEN)
            final_scope_2 = rgba_blend(final_scope_2, shadow_texture);
    }
    else
    {
        if (RETICLE_TYPE != RT_ADDITIVE && (RETICLE_TYPE == RT_GIPERON || FFP != 0))
            final_scope_2 = rgba_blend(final_scope_2, mark_texture);
        final_scope_2 = rgba_blend(final_scope_2, mark_shadow);
        final_scope_2 = rgba_blend(final_scope_2, inside);
        if (RETICLE_TYPE != RT_SCREEN)
            final_scope_2 = rgba_blend(final_scope_2, shadow_texture);
        if (!(RETICLE_TYPE == RT_ADDITIVE || RETICLE_TYPE == RT_GIPERON || FFP != 0))
            final_scope_2 = rgba_blend(final_scope_2, mark_texture);
        if (RETICLE_TYPE == RT_GIPERON)
            final_scope_2 = rgba_blend(final_scope_2, giperon_sfp);
    }
    final_scope_2 = rgba_blend(final_scope_2, zoom_switch_shadow);

    // Opaque FP16 glass payload before final compositing, in native linear space.
    if (trace_layers)
        return float4(dot(back, float3(1.0f, 1.0f, 1.0f) / 3.0f), final_scope_1.a, final_scope_2.a, 1.0f);

    // NO duplicate tonemap/display curve: main target is FP16 working space
    // before recordPost / recordGrade.
    float3 final_scope = lerp(back, final_scope_1.rgb, final_scope_1.a);
    if (RETICLE_TYPE == RT_ADDITIVE)
        final_scope = saturate(final_scope + mark_texture.rgb * mark_texture.a);
    final_scope = lerp(final_scope, final_scope_2.rgb, final_scope_2.a);

#ifdef OGSR_RETICLE_PSO_PUPIL
    // The pupil occludes scene, reticle and inside layers together.
    if (pso_pupil)
    {
        float pupil_a = pso_pupil_alpha(pupil_q);
        if (pupil_a > 0.001f)
        {
            float3 pupil_ref = sample_real_housing_light(screen_tc, I.tc0, r_mesh, outer_lim, body_dx, body_dy);
            float pupil_up = 0.5f;
            if (abs(lg_det) > 1e-14f)
            {
                float2 q_px = lg_pixels(pupil_q, lg_a, lg_b, lg_det);
                pupil_up = saturate(0.5f + 0.5f * q_px.y / max(length(q_px), 1e-5f));
            }
            float3 wall = pso_pupil_wall(saturate(pupil_t), pupil_ring_fw, pupil_up, pupil_ref, final_scope);
            wall *= 1.0f - smoothstep(1.5f, 2.0f + pip_eyecup_p.w, length(pip_eyecup_p.xy));
            final_scope = lerp(final_scope, wall, pupil_a);
        }
        return float4(final_scope, lmask);
    }
#endif

    // main.blur.src.raw optical-glass payload: R/G are mean RGB without/with
    // the additive bevel term, including the glass/bezel seam lerp. B is r_norm.
    // R/G are pre-OM-blend. Alpha 1 writes the payload directly to FP16.
    if (trace_radius >= 0.0f)
    {
        float4 layer_no_bevel = 0.0f;
        if (RETICLE_TYPE != RT_SCREEN)
        {
            float bw = dot(back_no_bevel, float3(0.299f, 0.587f, 0.114f));
            mark_shadow_blue.w *= saturate(bw);
            layer_no_bevel = rgba_blend(layer_no_bevel, mark_shadow_blue);
        }
        layer_no_bevel = rgba_blend(layer_no_bevel, vignette);
        float3 scope_no_bevel = lerp(back_no_bevel, layer_no_bevel.rgb, layer_no_bevel.a);
        if (RETICLE_TYPE == RT_ADDITIVE)
            scope_no_bevel = saturate(scope_no_bevel + mark_texture.rgb * mark_texture.a);
        scope_no_bevel = lerp(scope_no_bevel, final_scope_2.rgb, final_scope_2.a);
        float3 scope_with_bevel = final_scope;
        if (bezel_blend > 0.001f)
        {
            scope_no_bevel = lerp(scope_no_bevel, bezel_col.rgb, bezel_blend);
            scope_with_bevel = lerp(scope_with_bevel, bezel_col.rgb, bezel_blend);
        }
        float3 mean_rgb = float3(1.0f, 1.0f, 1.0f) / 3.0f;
        return float4(dot(scope_no_bevel, mean_rgb), dot(scope_with_bevel, mean_rgb), trace_radius, 1.0f);
    }

    if (bezel_blend > 0.001f)
    {
        float3 blended = lerp(final_scope, bezel_col.rgb, bezel_blend);
        float alpha = lerp(1.0f, bezel_col.a, bezel_blend);
#ifdef R5_LENS_DISPLAY
        float3 glass = lerp(r5ToDisplay(back), r5OverlayResponse(final_scope_1.rgb), final_scope_1.a);
        glass = lerp(glass, r5OverlayResponse(final_scope_2.rgb), final_scope_2.a);
        backLayer = float4(r5_bezel_sample, 0.5f * alpha * lmask);
        scope1Layer = float4(r5_bezel_factor, bezel_blend, 0.0f, 0.0f);
        scope2Layer = float4(glass, 0.0f);
        return float4(blended, alpha * lmask >= 0.999f ? alpha * lmask : 0.0f);
#else
        return float4(blended, alpha * lmask);
#endif
    }
#ifdef OGSR_RETICLE_LENS_MRT
    // FXC /O3 folds away the layer writes with a float comparison here.
    // Compare the exact full-coverage bit pattern to leave the feathered pixels' layers zero.
    if (asuint(lmask) != asuint(1.0f))
        return float4(final_scope, lmask);

    backLayer = float4(back, 1.0f);
    scope1Layer = final_scope_1;
    scope2Layer = final_scope_2;
#endif
    return float4(final_scope, lmask);
}
)";

// The display variant of the lens also needs R4's ACES functions.
inline constexpr auto joined = level_r4_aces_shader::join("#ifdef R5_LENS_DISPLAY\n",
    level_r4_aces_shader::source, "#endif\n", body);
inline constexpr auto& source = joined.text;

} // namespace level_reticle_shader
