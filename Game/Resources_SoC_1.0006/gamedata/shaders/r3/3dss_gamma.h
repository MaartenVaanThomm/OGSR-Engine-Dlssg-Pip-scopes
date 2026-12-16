/*
    =====================================================================
    3dss_gamma.h - lens of the 3D scopes, shared by 3dss_reticle.ps, 3dss_reticle_pso.ps
    and 3dss_reticle_susat.ps.

    Ported from 3DSS for GAMMA (models_scope_reticle.ps of the GAMMA Romeo install, with its
    OWC changes), which is based on Shader 3D Scopes by LVutner and party_50:
    https://www.moddb.com/mods/stalker-anomaly/addons/shader-3d-scopes
    PiP adaptation for this fork by Claude Opus 5.5 (Anthropic). With PiP the picture keeps the
    pip-dlssg glass edge (thick glass bending at the rim, inner tube wall reflection).

    Everything in the glass comes from the lens geometry seen from the eye (V_tangent):
    - the exit pupil shadow: a circle projected back by the eye relief, soft edge;
    - the field stop: the reticle circle projected forward (at infinity), sharp edge;
    when the lens moves or tilts against the eye the two circles slide in opposite
    directions (soft gradient on one side, sharp crescent on the other).
    =====================================================================
*/

#ifndef S3DS_GAMMA_H
#define S3DS_GAMMA_H

#define SCOPE_PRECISION_MODE 0 // GAMMA uses 1 (a 0.0039 skew made for its own meshes)
#define OWC_SCOPE_FOLLOW 1 // reticle and field stop at infinity on the scope's axis
#define REFLECTIONS_FACTOR 0.0 // static environment reflection (s_reflection) on the glass; off (GAMMA: 0.3)
#define SPECULAR_FACTOR 2.0
#define S3DS_RETICLE_SATURATION 1.35 // lit reticle colours (s3ds_vivid, OWC)
#define S3DS_RETICLE_BRIGHTNESS 1.58125

#define PI 3.1415926

// PiP glass edge (pip-dlssg / organika): thick glass bending at the rim and the reflection of the image
// on the inner tube wall. Radii as a fraction of the glass radius.
#define PIP_GLASS_START 0.56 // where the bend begins (the centre stays flat)
#define PIP_GLASS_BEND 0.38 // bend and fold-over strength (0.25 subtle .. 0.38 strong)
#define PIP_GLASS_DISPERSION 0.14 // RGB split in the bend
#define PIP_GLASS_SOFTNESS 0.004 // tangential softening in the fold
#define PIP_GLASS_TAPS 33 // spectral samples
#define PIP_GLASS_EDGE_DARK 0.26 // darkening of the bend at the edge
#define PIP_TUBE_REFL_STRENGTH 2.4 // tube wall reflection (anomaly / fire / sky light)
#define PIP_TUBE_RIM_CRISP 1.75 // sharpness of the bright arc at the very edge
#define PIP_MIRROR_START 0.82 // where the reflecting band begins
#define PIP_MIRROR_POWER 1.48 // curvature of the cylindrical reflection
#define PIP_MIRROR_ROUGH_TANG 0.032 // spread of the reflection along the tube
#define PIP_MIRROR_ROUGH_RAD 0.028 // radial softness of the reflection
#define PIP_MIRROR_BAFFLE_FALLOFF 0.6 // damping of light from the centre by the blackened tube

#define RT_NONE 0
#define RT_LED 1
#define RT_LED_MASKED 2
#define RT_ACOG 3
#define RT_SPECTER 4
#define RT_GIPERON 5
#define RT_SCREEN 6
#define RT_ADDITIVE 7

#define IT_NONE 0
#define IT_NV 1
#define IT_THERMAL 2
#define IT_THERMAL_COLOR 3

#define ST_NVG_BLUR 0
#define ST_PARALLAX_SHADOW 1
#define ST_SEE_THROUGH 2
#define ST_THERMAL_PIXELATION 3
#define ST_CHROMATISM 4

#define SETTING(settings, shift) (settings & (1 << shift))

Texture2D s_prev_frame;
Texture2D s_main_scene;
Texture2D s_inside;
Texture2D s_dirt;
Texture2D s_heat_map;
TextureCube s_reflection;

// After the texture declarations: the clamp helpers sample s_prev_frame.
#include "pip_lens_clamp.h"

float4 m_hud_params;
uniform float4 s3ds_param_1;
uniform float4 s3ds_param_2;
uniform float4 s3ds_param_3;
uniform float4 s3ds_param_4;
uniform float4 s3ds_pip_params;
// x: eye relief, y: exit pupil (console overrides, 0 = weapon config),
// z: 1 = reticle and field stop fitted to the visible glass (r_3dss_pip_reticle_fit)
uniform float4 s3ds_pip_optics;
uniform float4 mark_number;
uniform float4 mark_color;

struct vf
{
    float4 hpos : SV_Position;
    float2 tc0 : TEXCOORD0;
    float3 w_P : POSITION0;
    float3 w_T : TANGENT0;
    float3 w_B : BINORMAL0;
    float3 w_N : NORMAL0;
    float3 v_P : POSITION1;
    float3 v_T : TANGENT1;
    float3 v_B : BINORMAL1;
    float3 v_N : NORMAL1;
};

float3x3 cotangent_frame(float3 N, float3 P, float2 uv)
{
    float3 dp1 = ddx(P);
    float3 dp2 = ddy(P);
    float2 duv1 = ddx(uv);
    float2 duv2 = ddy(uv);

    float3 dp2perp = cross(dp2, N);
    float3 dp1perp = cross(N, dp1);
    float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    float3 B = dp2perp * duv1.y + dp1perp * duv2.y;

    float invmax = rsqrt(max(dot(T, T), dot(B, B)));
    return float3x3(T * invmax, B * invmax, N);
}

float4 sample_shadow(float2 tc, float shadow_width)
{
    float a = smoothstep(0.5 - shadow_width, 0.5, distance(tc, float2(0.5, 0.5)));
    return float4(0, 0, 0, a);
}

float4 sample_zoom_switch_shadow(float2 tc, float min_zoom, float max_zoom)
{
    float shift = smoothstep(min_zoom, max_zoom, ogse_c_screen.x);
    float a = smoothstep(1 - 0.1, 1, distance(tc, float2(0.5 + shift * 3, 0.5)));
    float b = smoothstep(1 - 0.4, 1, distance(tc, float2(-2.5 + shift * 3, 0.5)));
    return float4(0, 0, 0, a * b);
}

float2 project(float2 tc, float2 tangent, float distance, float size)
{
    float2 parallax_tc = tc - tangent * distance;
    parallax_tc.x = (parallax_tc.x + (size - 1) / 2) / size;
    parallax_tc.y = (parallax_tc.y + (size - 1) / 2) / size;
    return parallax_tc;
}

float4 blur_sample(float2 uv)
{
    float4 color = float4(0, 0, 0, 0);
    float blur_amount = 0.006;
    float dither_amount = 0.006;

    float2 offsets[9] = {float2(-1, -1), float2(0, -1), float2(1, -1), float2(-1, 0), float2(0, 0), float2(1, 0), float2(-1, 1), float2(0, 1), float2(1, 1)};
    float weights[9] = {1.0 / 16.0, 2.0 / 16.0, 1.0 / 16.0, 2.0 / 16.0, 4.0 / 16.0, 2.0 / 16.0, 1.0 / 16.0, 2.0 / 16.0, 1.0 / 16.0};

    // Generate a small random offset for dithering
    float2 dither =
        float2((frac(sin(dot(uv, float2(12.9898, 78.233))) * 43758.5453) - 0.5) * dither_amount, (frac(sin(dot(uv, float2(93.9898, 67.345))) * 43758.5453) - 0.5) * dither_amount);

    for (int i = 0; i < 9; i++)
    {
        color += pip_prev_sample(uv + offsets[i] * blur_amount + dither) * weights[i];
    }

    return color;
}

float3 chroma_sample(float2 lens_tc, float2 back_tc, float current_fov, float power)
{
    float3 color_sum = float3(0, 0, 0);
    float3 weight_sum = float3(0, 0, 0);

    for (int i = 0; i <= 16; ++i)
    {
        float step = i / 16.0;

        float2 delta = lens_tc - 0.5;
        float zoom_multiplier = min(1, 0.004 * (180 / current_fov));
        delta = sign(delta) * pow(abs(delta), 3.5) * (2 * power + zoom_multiplier);
        float2 coord = back_tc + (step - 0.5) * delta;

        float3 weight = float3(step, 1.0 - abs(step + step - 1.0), 1.0 - step);
        weight = lerp(float3(0.5, 0.5, 0.5), weight, 2.0);

        float3 color = pip_prev_sample(coord).rgb;
        color_sum += color * color * weight;

        weight_sum += weight;
    }

    return max(0.0001, sqrt(color_sum / weight_sum));
}

float3 back_image_sample(float2 lens_tc, float2 back_tc, float current_fov, float power, bool blur, bool chroma)
{
    if (blur)
    {
        return blur_sample(back_tc);
    }

    if (chroma)
    {
        return chroma_sample(lens_tc, back_tc, current_fov, power);
    }

    return pip_prev_sample(back_tc).rgb;
}

float3 apply_nvg(float2 tc, float3 img)
{
    img = BlackandWhite(img);
    img = Brightness(img, 0.45, 7);
    img = clamp(img, 0, 1);
    img = LevelsPass(img);
    img = Grain1(img, tc);
    img = Grain2(img, tc);
    return img;
}

float3 lcd_effect(int2 hpos)
{
    float pb = 0.4;
    float3 lcdColor = float3(pb, pb, pb);

    int px = int(fmod(hpos.x, 3));
    if (px == 1)
        lcdColor.r = 1;
    else if (px == 2)
        lcdColor.g = 1;
    else
        lcdColor.b = 1;

    float sclV = 0.25;
    if (int(fmod(hpos.y, 3)) == 0)
        lcdColor.rgb = float3(sclV, sclV, sclV);

    return lcdColor;
}

float2 fisheye_shift(float2 uv, float progress, float2 center)
{
    uv -= center;

    float ratio = 1;
    float pUvX = pow(uv.x * ratio, 2);
    float pUvY = pow(uv.y, 2);
    float pSum = pUvX + pUvY;
    float multiplier = 10 * (1 - progress);
    float strength = 1 - multiplier * pSum;
    uv *= strength;

    uv += center;
    return uv;
}

float2 fisheye(float2 tc, float2 tangent)
{
    float FISHEYE_STRENGTH = -0.3;
    float FISHEYE_PROJECT = 2;

    float fish_power = 1 + FISHEYE_STRENGTH * length(tangent);
    float2 fished = fisheye_shift(tc, fish_power, project(float2(0.5, 0.5), tangent, FISHEYE_PROJECT, 1.0));
    return fished - tc;
}

float current_lum()
{
    float lum_min = 0.85;
    float lum_max = 3;
    float lum = s_tonemap.Load(int3(0, 0, 0)).x;
    return clamp(1 - (lum - lum_min) / (lum_max - lum_min), 0, 1);
}

float4 rgba_blend(float4 b, float4 a)
{
    float na = a.a + b.a * (1 - a.a);
    float3 nc = na > 0 ? (a.rgb * a.a + b.rgb * b.a * (1 - a.a)) / na : float3(0, 0, 0);
    return float4(nc, na);
}


float3 HSVtoRGB(float3 hsv)
{
    if (hsv.y == 0.0)
        return hsv.z;

    float i = floor(hsv.x * 6.0);
    float f = hsv.x * 6.0 - i;
    float p = hsv.z * (1.0 - hsv.y);
    float q = hsv.z * (1.0 - f * hsv.y);
    float t = hsv.z * (1.0 - (1.0 - f) * hsv.y);

    i = fmod(i, 6.0);

    if (i == 0.0)
        return float3(hsv.z, t, p);
    else if (i == 1.0)
        return float3(q, hsv.z, p);
    else if (i == 2.0)
        return float3(p, hsv.z, t);
    else if (i == 3.0)
        return float3(p, q, hsv.z);
    else if (i == 4.0)
        return float3(t, p, hsv.z);
    return float3(hsv.z, p, q);
}

float3 tonemap(float3 color, float3 v_pos)
{
    float fog = saturate(length(v_pos) * fog_params.w + fog_params.x);
    color = lerp(color, fog_color, fog);
    color = lerp(color, fog_color, saturate(fog * fog));

    color *= s_tonemap.Load(int3(0, 0, 0)).x;
    const float fWhiteIntensity = 1.7;
    const float fWhiteIntensitySQR = fWhiteIntensity * fWhiteIntensity;
    return (color * (1 + color / fWhiteIntensitySQR)) / (color + 1);
}

// Procedural 3D-lit matte rubber/anodized scope ring matched to real deferred weapon lighting in s_main_scene ($user$generic0)

// Screen pixels of a lens UV offset (used by the painted bezel of the enlarged lens)
float2 lg_pixels(float2 dtc, float2 a, float2 b, float det)
{
    return float2(b.y * dtc.x - b.x * dtc.y, -a.y * dtc.x + a.x * dtc.y) / det;
}

// ---- PiP glass edge (pip-dlssg / organika) ------------------------------------------------

// Thick curved meniscus + fold-over wrap with spectral RGB dispersion & smooth continuous tangential softness
float3 pip_thick_glass_sample(float2 back_tc, float r_norm, float2 dir, float uv_scale, float2 a, float2 b, float det)
{
    float u = saturate((r_norm - PIP_GLASS_START) / max(1.0 - PIP_GLASS_START, 1e-4));
    // Smooth C2 bend that compresses straight lines into circular arcs and folds back over at r > ~0.83
    float inward_norm = PIP_GLASS_BEND * (0.45 * pow(u, 2.2) + 0.55 * pow(u, 3.6));
    float2 dtc_base = -dir * (0.5 * inward_norm);
    float2 tang = float2(-dir.y, dir.x);
    float tang_blur = PIP_GLASS_SOFTNESS * pow(u, 2.2);

    float3 sum = float3(0, 0, 0);
    float3 wsum = float3(0, 0, 0);
    int taps = max(PIP_GLASS_TAPS, 3);
    float inv_taps = 1.0 / float(taps - 1);

    [loop] for (int i = 0; i < taps; ++i)
    {
        float s = float(i) * inv_taps;           // 0 = red end, 1 = blue end
        float sp = 2.0 * s - 1.0;                // -1 .. +1
        float k = 1.0 + PIP_GLASS_DISPERSION * sp;

        // Smooth golden-angle spread across [-tang_blur, +tang_blur] (eliminates bimodal double-edge ghosting)
        float t_wave = sin(float(i) * 2.39996323);
        float t_jit = t_wave * (0.35 + 0.65 * abs(sp)) * tang_blur;
        float2 dtc = dtc_base * k + tang * t_jit;
        float2 uv_off = lg_pixels(dtc, a, b, det) * screen_res.zw * uv_scale;
        float2 suv = clamp(back_tc + uv_off, float2(0.002, 0.002), float2(0.998, 0.998));

        float3 w = float3(
            saturate(1.25 - 2.0 * s),
            saturate(1.05 - abs(sp)),
            saturate(2.0 * s - 0.75)
        ) + 0.14;

        sum += pip_prev_sample0(suv).rgb * w;
        wsum += w;
    }

    return sum / wsum;
}

// Helper: hue-preserving specular response capped to passive reflectance ceiling (prevents bright o-ring on uniform sky)
float3 pip_mirror_response(float3 c)
{
    float lmax = max(c.r, max(c.g, c.b));
    float lmin = min(c.r, min(c.g, c.b));
    float chroma = lmax - lmin;
    float hi = pow(saturate(lmax * 1.15 - 0.06), 1.25);
    float col_boost = 1.0 + chroma * 0.90;
    float luma_avg = dot(c, float3(0.299, 0.587, 0.114));
    float3 c_vivid = max(0.0, lerp(luma_avg.xxx, c, 1.25));
    float3 raw = c_vivid * (hi * col_boost);
    float peak = max(raw.r, max(raw.g, max(raw.b, 1e-4)));
    return raw * min(1.0, 1.05 / peak);
}

// Energy-conserving curved cylindrical-mirror reflection along beveled glass edge & inner tube wall (PiP v8l)
// Returns float4(reflected_radiance_rgb, fresnel_blend_weight)
float4 pip_tube_wall_reflection(float2 back_tc, float lg_r, float r_norm, float2 dir, float2 v_tan_xy, float uv_scale, float2 a, float2 b, float det)
{
    float r_start = clamp(PIP_MIRROR_START, 0.65, 0.94);
    float t = saturate((r_norm - r_start) / max(1.0 - r_start, 1e-4));

    const float r_max = 0.93;
    float r_src = r_max * pow(max(1.0 - t, 0.0), PIP_MIRROR_POWER);

    // Physical grazing Fresnel & matte-black tube baffle attenuation
    float grazing = 0.025 + 0.975 * pow(saturate(r_src / r_max), PIP_MIRROR_BAFFLE_FALLOFF);

    // Smooth non-spiky entry (0 -> 0.55) shifting reflection peak cleanly to the outer bevel instead of creating an inner ring
    float rim_env = smoothstep(0.0, 0.55, t) * (1.0 - smoothstep(0.86, 1.0, t));
    float fresnel_w = saturate(grazing * rim_env * PIP_TUBE_REFL_STRENGTH * lerp(0.75, PIP_TUBE_RIM_CRISP, smoothstep(0.45, 0.85, t)));

    float2 dir_par = normalize(dir + clamp(v_tan_xy * 0.20, float2(-0.16, -0.16), float2(0.16, 0.16)));
    float2 tang_par = float2(-dir_par.y, dir_par.x);
    float2 cur_dtc = dir * lg_r;
    float2 px_scale = screen_res.zw * uv_scale;

    const float rad_offs[3]  = { -1.0, 0.0, 1.0 };
    const float rad_ws[3]    = { 0.55, 1.0, 0.55 };
    const float tang_offs[5] = { -1.0, -0.5, 0.0, 0.5, 1.0 };
    const float tang_ws[5]   = { 0.35, 0.80, 1.0, 0.80, 0.35 };

    float3 refl_accum = float3(0, 0, 0);
    float w_total = 0.0;

    [unroll] for (int ri = 0; ri < 3; ++ri)
    {
        float r_tap = clamp(r_src + rad_offs[ri] * PIP_MIRROR_ROUGH_RAD, 0.0, 0.96);
        float rw = rad_ws[ri];

        [unroll] for (int ti = 0; ti < 5; ++ti)
        {
            float2 pt_norm = dir_par * r_tap + tang_par * (tang_offs[ti] * PIP_MIRROR_ROUGH_TANG);
            float2 dtc = pt_norm * 0.5 - cur_dtc;
            float2 suv = clamp(back_tc + lg_pixels(dtc, a, b, det) * px_scale, float2(0.002, 0.002), float2(0.998, 0.998));

            float3 g = pip_mirror_response(pip_prev_sample0(suv).rgb);
            float w = rw * tang_ws[ti];
            refl_accum += g * w;
            w_total += w;
        }
    }

    float3 refl_col = refl_accum / max(w_total, 1e-4);
    return float4(refl_col, fresnel_w);
}

// ---- GAMMA (models_scope_reticle.ps) -------------------------------------------------

// OWC: the tangent frame of SCOPE_PRECISION_MODE 1, the skew added to the unit tangent and binormal
float3x3 precision_skew_frame(float3 v_T, float3 v_B, float3 v_N)
{
    return float3x3(normalize(v_T) + 0.0039, normalize(v_B) + 0.0039, normalize(v_N));
}

// OWC: where the scope points on screen (screen UV, y down), through the HUD projection (m_P in the
// lens pass). ok is false when that direction doesn't face forward.
float2 owc_axis_uv(float3 v_P, float3 v_T, float3 v_B, float3 v_N, out bool ok)
{
    float3x3 skew = precision_skew_frame(v_T, v_B, v_N);
    float3 n = normalize(SCOPE_PRECISION_MODE == 1 ? cross(skew[0], skew[1]) : v_N);
    float3 axis = dot(-v_P, n) >= 0 ? -n : n; // away from the eye
    float4 h = mul(m_P, float4(axis, 0));
    ok = h.w > 0.0001;
    float2 ndc = ok ? h.xy / h.w : float2(0, 0);
    return ndc * float2(0.5, -0.5) + 0.5;
}

// OWC: a reticle coordinate re-centred on the screen pixel c_px at the scale and roll it has at this
// pixel (its screen derivatives). Called outside any branch (derivatives).
float2 owc_anchor(float2 tc, float2 hpos, float2 c_px)
{
    float2 jx = ddx(tc);
    float2 jy = ddy(tc);
    float2 d = hpos - c_px;
    return 0.5 + jx * d.x + jy * d.y;
}

// OWC: lit reticle colours brighter and more saturated
float3 s3ds_vivid(float3 c)
{
    float l = dot(c, float3(0.299, 0.587, 0.114));
    return max(lerp(l.xxx, c, S3DS_RETICLE_SATURATION), 0.0) * S3DS_RETICLE_BRIGHTNESS;
}

float sample_vignette(float2 tc)
{
    float dist = length(tc - 0.5);
    float vig = 1.0 - dist * 2;
    return pow(vig, dist * 1.0);
}

float4 sample_specular(float3 pnt, float3 normal, float3 light_direction)
{
    float w = pow(abs(dot(normalize(pnt + light_direction), normal)), 3072);
    return float4(L_sun_color.rgb * w, w);
}

float3 sample_lens_normalmap(float2 tc, float radius)
{
    float2 xy = (tc - 0.5) * 2;
    return float3(xy, sign(radius) * sqrt(pow(radius, 2) - dot(xy, xy)));
}

float3 sample_reflections(float2 tc, float parallax_factor, float radius, float3x3 TBNw_inv, float3 w_pos, float3 w_nrm)
{
    float3 normalmap = sample_lens_normalmap(tc, radius);
    float3 lensnormal = normalize(float3(dot(normalmap, TBNw_inv[0]), dot(normalmap, TBNw_inv[1]), dot(normalmap, TBNw_inv[2])));

    float3 reflections = s_reflection.SampleLevel(smp_base, reflect(normalize(normalize(w_pos - eye_position) - normalize(w_nrm) * parallax_factor), lensnormal), 0).rgb;
    reflections *= sample_vignette(tc);

    return reflections * normalize(0.3 + L_ambient.rgb + L_hemi_color.rgb);
}

float sample_reflections_weight(float dirt_factor, float3 w_pos, float3 w_nrm, float lum, bool see_through)
{
    float angle_factor = smoothstep(0, 0.03, (dot(normalize(w_pos - eye_position), normalize(w_nrm)) + 1) / 2);
    if (!see_through)
        angle_factor = lerp(1, angle_factor, m_hud_params.x);
    return angle_factor * smoothstep(0, 1, lum) * pow(1 - dirt_factor, 10) * REFLECTIONS_FACTOR;
}

float3 sample_specular(float2 tc, float parallax_factor, float radius, float specular_factor, float dirt_factor, float3x3 TBNw_inv, float3 w_pos, float3 w_nrm, bool see_through)
{
    float3 normalmap = sample_lens_normalmap(tc, radius);

    float angle_factor = smoothstep(0, 0.03, (dot(normalize(w_pos - eye_position), normalize(w_nrm)) + 1) / 2);
    if (!see_through)
        angle_factor = lerp(1, angle_factor, m_hud_params.x);

    float4 specular = sample_specular(normalize(normalize(w_pos - eye_position) - normalize(w_nrm) * parallax_factor),
                                      normalize(float3(dot(normalmap, TBNw_inv[0]), dot(normalmap, TBNw_inv[1]), dot(normalmap, TBNw_inv[2]))), normalize(L_sun_dir_w)) * 4;
    specular.w *= L_material.g * angle_factor;
    specular.w = min(1, specular.w);
    specular.w *= pow(1 - dirt_factor, 10);
    specular.w *= specular_factor;

    return specular.rgb * specular.a * normalize(0.3 + L_ambient.rgb + L_hemi_color.rgb);
}

// The lens colour. lens_tc: 0..1 across the visible glass (after the lens_scale remap of the caller).
// No early return may come before this call in the caller (derivatives).
float3 s3ds_lens(vf I, float2 lens_tc, float3x3 TBNw_inv)
{
    const bool pip = s3ds_pip_params.y > 0.5;

    float RETICLE_SIZE = s3ds_param_1.x;
    float EYE_RELIEF = (pip && s3ds_pip_optics.x > 0) ? s3ds_pip_optics.x : s3ds_param_1.y;
    float EXIT_PUPIL = (pip && s3ds_pip_optics.y > 0) ? s3ds_pip_optics.y : s3ds_param_1.z;
    int FFP = s3ds_param_1.w;

    float MIN_ZOOM_FOV = m_hud_params.w * 0.75;
    float MAX_ZOOM_FOV = m_hud_params.y * 0.75;
    float REFLECTION_HUE = s3ds_param_2.x;
    int MIN_ZOOM_1X = s3ds_param_2.z;
    float ZOOM_FACTOR = s3ds_param_2.w; // weapon key 3d_zoom_factor (1 = no digital zoom)

    int IMAGE_TYPE = s3ds_param_3.x;
    int RETICLE_TYPE = s3ds_param_3.y;
    float DIRT_INTENSITY = s3ds_param_3.z;
    float CHROMA_POWER = s3ds_param_3.w;

    float3 LENS_COLOR = s3ds_param_4.xyz;
    int SETTINGS = s3ds_param_4.w;
    float3 RETICLE_COLOR = s3ds_vivid(mark_color.rgb);

    // ZOOM_FACTOR = 1 => (0, 1); ZOOM_FACTOR = 1.5 => (0.4, 1.1)
    float IMAGE_PROJECT = 0.8 * ZOOM_FACTOR - 0.8;
    float IMAGE_SIZE = 0.2 * ZOOM_FACTOR + 0.8;

    float RETICLE_PROJECT = 10;
    float SHADOW_WIDTH = 0.15;

#if SCOPE_PRECISION_MODE
    float3x3 TBN = precision_skew_frame(I.v_T, I.v_B, I.v_N);
#else
    float3x3 TBN = cotangent_frame(I.v_N, I.v_P, lens_tc);
#endif
    float3 V_tangent = normalize(float3(dot(-I.v_P, TBN[0]), dot(-I.v_P, TBN[1]), dot(-I.v_P, TBN[2])));

    // PiP lens_scale enlarges the glass. er_real: eye-to-glass distance / visible glass diameter, from the
    // derivatives. r_3dss_pip_reticle_fit 1: the reticle and the field stop span the visible glass (0: the
    // weapon config's size, GAMMA). r_3dss_pip_eye_relief_fit > 0: the exit pupil at that multiple of
    // er_real (0: eye relief from the config or r_3dss_pip_eye_relief).
    float2 tc_a = ddx(lens_tc);
    float2 tc_b = ddy(lens_tc);
    float tc_det = tc_a.x * tc_b.y - tc_b.x * tc_a.y;
    float area_v = length(cross(ddx(I.v_P), ddy(I.v_P)));
    if (pip && abs(tc_det) > 1e-14 && area_v > 1e-14 && I.v_P.z > 0.01)
    {
        float er_real = I.v_P.z / sqrt(area_v / abs(tc_det));
        if (s3ds_pip_optics.z > 0.5)
            RETICLE_SIZE = 1 + RETICLE_PROJECT / er_real;
        if (s3ds_pip_optics.w > 0)
            EYE_RELIEF = er_real * s3ds_pip_optics.w;
    }

    float current_zoom = max(MIN_ZOOM_FOV / ogse_c_screen.x, 1);
    float zoom_part = max(0, (ogse_c_screen.x - MIN_ZOOM_FOV) / (MAX_ZOOM_FOV - MIN_ZOOM_FOV));
    if (MAX_ZOOM_FOV == MIN_ZOOM_FOV)
        zoom_part = 0;

    if (MIN_ZOOM_1X)
    {
        IMAGE_PROJECT *= zoom_part;
        IMAGE_SIZE = 1 + (IMAGE_SIZE - 1) * zoom_part;
    }

    if (!SETTING(SETTINGS, ST_CHROMATISM))
        CHROMA_POWER = 0;

    float lum = current_lum();

    // Sight reticle
    float2 reticle_lens_tc = project(lens_tc, V_tangent.xy, RETICLE_PROJECT, RETICLE_SIZE);
    float2 reticle_tc = project(lens_tc, V_tangent.xy, RETICLE_PROJECT, RETICLE_SIZE * (FFP || RETICLE_TYPE == RT_GIPERON ? current_zoom : 1));

    // OWC: the reticle and its field stop at infinity on the scope's axis, same size
    bool owc_axis_ok;
    float2 owc_axis = owc_axis_uv(I.v_P, I.v_T, I.v_B, I.v_N, owc_axis_ok);
    float owc_follow = (OWC_SCOPE_FOLLOW && owc_axis_ok) ? saturate(m_hud_params.x) : 0;
    float2 owc_axis_px = owc_axis * screen_res.xy;
    float2 owc_lens_tc = owc_anchor(reticle_lens_tc, I.hpos.xy, owc_axis_px);
    float2 owc_reticle_tc = owc_anchor(reticle_tc, I.hpos.xy, owc_axis_px);
    reticle_lens_tc = lerp(reticle_lens_tc, owc_lens_tc, owc_follow);
    reticle_tc = lerp(reticle_tc, owc_reticle_tc, owc_follow);

    float2 fish = fisheye(lens_tc, V_tangent.xy) / current_zoom;
    reticle_lens_tc += fish;
    reticle_tc += fish;

    // Without PiP: the weapon's aim-point correction of the reticle texture (3d_reticle_offset)
    if (!pip && mark_number.w > 0)
    {
        float ro_qx = floor(mark_number.w / 4096.0);
        float ro_qy = mark_number.w - ro_qx * 4096.0;
        reticle_tc -= float2(ro_qx, ro_qy) / 4095.0 * 0.2 - 0.1;
    }

    float4 mark_texture = float4(0, 0, 0, 0);
    if (reticle_tc.x >= 0 && reticle_tc.x <= 1 && reticle_tc.y >= 0 && reticle_tc.y <= 1)
        mark_texture = s_base.Sample(smp_base, clamp(reticle_tc, 0, 1));

    float4 giperon_sfp = float4(0, 0, 0, 0);
    if (RETICLE_TYPE == RT_GIPERON)
    {
        mark_texture = mark_texture.r;
        float finder = s_base.Sample(smp_base, clamp(reticle_lens_tc, 0, 1)).g;

        float shift_3x = 0.053;
        float zoom_corrected = pow(saturate(zoom_part), 1.069);
        float angle = -PI * (zoom_corrected + shift_3x) / (1 + shift_3x);

        float2 tc = reticle_lens_tc - 0.5;
        tc = float2(tc.x * cos(angle) - tc.y * sin(angle), tc.x * sin(angle) + tc.y * cos(angle));
        tc += 0.5;
        float numbers = s_base.Sample(smp_base, clamp(tc + fisheye(lens_tc, V_tangent.xy), 0, 1)).b;
        giperon_sfp = float4(0, 0, 0, max(finder, numbers));
    }

    if (RETICLE_TYPE == RT_ACOG)
    {
        float3 black = float3(0, 0, 0);
        float3 text = float3(0.3, 0.3, 0.3);
        float tritium_lum = 0.2;
        mark_texture = rgba_blend(rgba_blend(float4(black, mark_texture.r), float4(RETICLE_COLOR * max(tritium_lum, lum * 2), mark_texture.g)), float4(text, mark_texture.b * lum));
    }

    if (RETICLE_TYPE == RT_LED || RETICLE_TYPE == RT_GIPERON)
    {
        mark_texture = float4(RETICLE_COLOR, mark_texture.a);
        giperon_sfp = float4(RETICLE_COLOR, giperon_sfp.a);
    }

    if (RETICLE_TYPE == RT_SPECTER)
    {
        float3 black = float3(0, 0, 0);
        float4 light = float4(0, 0, 0, 0);
        if (mark_number.x == 1)
            light = float4(RETICLE_COLOR, mark_texture.g);
        if (mark_number.x == 2)
            light = float4(RETICLE_COLOR, mark_texture.b);

        mark_texture = rgba_blend(float4(black, mark_texture.r), light);
    }

    if (RETICLE_TYPE == RT_LED_MASKED)
    {
        float3 black = float3(0, 0, 0);
        mark_texture = rgba_blend(float4(black, mark_texture.r), float4(RETICLE_COLOR, mark_texture.g));
    }

    if (!SETTING(SETTINGS, ST_SEE_THROUGH))
    {
        mark_texture.rgb *= m_hud_params.x;
        giperon_sfp.rgb *= m_hud_params.x;
    }

    // Specter switch shadow
    float4 zoom_switch_shadow = float4(0, 0, 0, 0);
    if (RETICLE_TYPE == RT_SPECTER)
        zoom_switch_shadow = sample_zoom_switch_shadow(reticle_lens_tc, MIN_ZOOM_FOV, MAX_ZOOM_FOV);

    // Sight bound (field stop) and its chromatic edge
    float4 mark_shadow = sample_shadow(reticle_lens_tc, 0.05);
    float4 mark_shadow_blue = sample_shadow(reticle_lens_tc, CHROMA_POWER / 2);
    mark_shadow_blue.rgb = float3(0.1, 0.1, 0.65);
    if (RETICLE_TYPE == RT_SCREEN)
    {
        if (reticle_lens_tc.y < 0 || reticle_lens_tc.y > 1 || reticle_lens_tc.x < 0 || reticle_lens_tc.x > 1)
            mark_shadow = float4(0, 0, 0, 1);
        else
            mark_shadow = float4(0, 0, 0, 0);
    }

    // Parallax shadow (exit pupil)
    float2 exit_pupil_tc = project(lens_tc, V_tangent.xy, -EYE_RELIEF, EXIT_PUPIL * (SETTING(SETTINGS, ST_SEE_THROUGH) ? 1 : m_hud_params.x));
    float4 shadow_texture = sample_shadow(exit_pupil_tc, SHADOW_WIDTH + 0.02 * (current_zoom - 1));
    if (!SETTING(SETTINGS, ST_PARALLAX_SHADOW))
        shadow_texture *= 1 - m_hud_params.x;

    // LED-illuminated scope interior
    float4 inside = s_inside.Sample(smp_base, clamp((reticle_lens_tc - 0.5) * 0.62 + 0.5, 0, 1));
    inside = float4(mark_color.rgb * inside.r, inside.a);
    if (RETICLE_TYPE == RT_SCREEN || RETICLE_TYPE == RT_SPECTER || RETICLE_TYPE == RT_ACOG || FFP)
        inside = float4(0, 0, 0, 0);

    // Dirt texture
    float3 normalmap = sample_lens_normalmap(lens_tc, 3);
    float3 lensnormal = normalize(float3(dot(normalmap, TBNw_inv[0]), dot(normalmap, TBNw_inv[1]), dot(normalmap, TBNw_inv[2])));
    float4 dirt = s_dirt.Sample(smp_base, lens_tc);
    dirt = saturate(float4((1 - dirt.rgb) * 1.5 * calc_model_lq_lighting(lensnormal), dirt.a * DIRT_INTENSITY));

    // Back image: the scene picture (PiP view or the main frame) around the screen centre, zoomed by
    // IMAGE_SIZE and moved with the eye's view into the glass by IMAGE_PROJECT (3d_zoom_factor)
    float2 screen_tc = I.hpos.xy * screen_res.zw;
    float zoom = lerp(1, IMAGE_SIZE, m_hud_params.x);
    float shift = lerp(0, IMAGE_PROJECT, m_hud_params.x);
    if (s3ds_pip_params.y > 1.5)
    {
        // true optical zoom (the engine renders the scope view at FOV / zoom): no digital zoom or parallax
        zoom = 1.0;
        shift = 0.0;
    }
    float2 scope_tc = (1.0 / zoom) * (screen_tc.xy - 0.5) + 0.5;
    float2 v_shift = V_tangent.xy;
    v_shift.x = v_shift.x / screen_res.x * screen_res.y;
    scope_tc = scope_tc + v_shift * shift;

    // PiP scope resolution (r_3dss_pip_res_scale)
    float pip_res_scale = (pip && s3ds_pip_params.z > 0.1) ? s3ds_pip_params.z : 1.0;
    scope_tc = (scope_tc - 0.5) * pip_res_scale + 0.5;

    if (RETICLE_TYPE == RT_SPECTER)
    {
        float smooth_zoom_part = smoothstep(0, 1, zoom_part);
        if (distance(lens_tc, float2(0.5 + smooth_zoom_part * 3, 0.5)) <= 1)
            scope_tc.x -= 0.2 * smooth_zoom_part * pip_res_scale;
        if (distance(lens_tc, float2(-2.5 + smooth_zoom_part * 3, 0.5)) <= 1)
            scope_tc.x += 0.2 * (1 - smooth_zoom_part) * pip_res_scale;
    }

    float3 back;
    if ((IMAGE_TYPE == IT_THERMAL || IMAGE_TYPE == IT_THERMAL_COLOR) && mark_number.x < 2)
    {
        float pixelate = SETTING(SETTINGS, ST_THERMAL_PIXELATION) ? int(current_zoom) : 1;
        scope_tc = (floor(scope_tc * screen_res.xy / pixelate) * pixelate + 0.5) / screen_res.xy;
        back = infrared(gbuffer_load_normal(scope_tc), gbuffer_load_depth(scope_tc), scope_tc * render_res.xy, scope_tc);
        if (mark_number.x == 1)
            back = 1 - back;
        if (IMAGE_TYPE == IT_THERMAL_COLOR)
            back = s_heat_map.Sample(smp_base, float2(back.x, 0.5));
    }
    else
    {
        bool blur = SETTING(SETTINGS, ST_NVG_BLUR) || m_hud_params.x == 0;
        if (pip && !blur && abs(tc_det) > 1e-14)
        {
            // PiP (pip-dlssg / organika): sharp centre, thick glass bending at the rim, tube wall reflection
            float2 lg_d = lens_tc - 0.5;
            float lg_r = length(lg_d);
            float2 lg_dir = lg_d / max(lg_r, 0.00001);
            float r_norm = saturate(lg_r * 2.0);
            float uv_scale = pip_res_scale / max(zoom, 0.01);

            if (r_norm > PIP_GLASS_START)
            {
                back = pip_thick_glass_sample(scope_tc, r_norm, lg_dir, uv_scale, tc_a, tc_b, tc_det);

                float u_edge = saturate((r_norm - PIP_GLASS_START) / max(1.0 - PIP_GLASS_START, 1e-4));
                float fold_shadow = 1.0 - PIP_GLASS_EDGE_DARK * pow(u_edge, 2.4);
                float lg_ang = dot(lg_dir, float2(-0.6, -0.8));
                float bevel_spec = smoothstep(0.89, 0.965, r_norm) * (1.0 - smoothstep(0.98, 1.0, r_norm)) *
                    (0.18 + 0.52 * pow(saturate(lg_ang), 2) + 0.30 * pow(saturate(-lg_ang), 3));

                back = back * fold_shadow + float3(0.06, 0.065, 0.07) * bevel_spec * (0.35 + 0.65 * lum);
            }
            else
                back = pip_prev_sample(scope_tc).rgb;

            if (r_norm > PIP_MIRROR_START)
            {
                float4 tube_refl = pip_tube_wall_reflection(scope_tc, lg_r, r_norm, lg_dir, v_shift, uv_scale, tc_a, tc_b, tc_det);
                float u_r = saturate((r_norm - PIP_GLASS_START) / max(1.0 - PIP_GLASS_START, 1e-4));
                float rim_att = 1.0 - PIP_GLASS_EDGE_DARK * pow(u_r, 2.4);
                float3 refl_target = tube_refl.rgb * (0.86 * rim_att);
                back += max(0.0, refl_target - back) * tube_refl.a;
            }
        }
        else
            back = back_image_sample(lens_tc, scope_tc, ogse_c_screen.x, CHROMA_POWER, blur, SETTING(SETTINGS, ST_CHROMATISM));
        back *= LENS_COLOR;
    }

    if (IMAGE_TYPE == IT_THERMAL || IMAGE_TYPE == IT_THERMAL_COLOR)
        back *= lcd_effect(I.hpos);

    if (IMAGE_TYPE == IT_NV && mark_number.x == 0)
        back = apply_nvg(scope_tc, back);

    // Reflections
    float3 layer1_color = HSVtoRGB(float3(REFLECTION_HUE, 0.16, 1));
    float3 layer2_color = HSVtoRGB(float3(REFLECTION_HUE - 0.1, 0.7, 1));
    float3 layer3_color = HSVtoRGB(float3(REFLECTION_HUE + 0.1, 0.4, 1));

    float4 reflections = float4(0, 0, 0, 0);
    if (REFLECTIONS_FACTOR > 0)
    {
        reflections.a = sample_reflections_weight(dirt.a, I.w_P, I.w_N, lum, SETTING(SETTINGS, ST_SEE_THROUGH));
        reflections.rgb = sample_reflections(lens_tc, 0, 3, TBNw_inv, I.w_P, I.w_N) * layer1_color;
        reflections.rgb += sample_reflections(lens_tc, 100, 2, TBNw_inv, I.w_P, I.w_N) * layer2_color;
        reflections.rgb += sample_reflections(lens_tc, 40, -1, TBNw_inv, I.w_P, I.w_N) * layer3_color;
    }

    // Specular
    float3 specular = sample_specular(lens_tc, 0, 3, SPECULAR_FACTOR, dirt.a, TBNw_inv, I.w_P, I.w_N, SETTING(SETTINGS, ST_SEE_THROUGH)) * layer1_color;
    specular += sample_specular(lens_tc, 100, 2, SPECULAR_FACTOR * 0.1, dirt.a, TBNw_inv, I.w_P, I.w_N, SETTING(SETTINGS, ST_SEE_THROUGH)) * layer2_color;
    specular += sample_specular(lens_tc, 40, -1, SPECULAR_FACTOR * 0.1, dirt.a, TBNw_inv, I.w_P, I.w_N, SETTING(SETTINGS, ST_SEE_THROUGH)) * layer3_color;

    // Vignette
    float4 vignette = float4(0, 0, 0, smoothstep(0.4, 2, 2 * length(lens_tc - float2(0.5, 0.5))));

    // Layers: chromatic field stop edge (weighted by the brightness behind it) and vignette under the
    // marks, then the marks, field stop, interior, exit pupil and reflections, then dirt
    float4 final_scope_1 = float4(0, 0, 0, 0);
    if (RETICLE_TYPE != RT_SCREEN)
    {
        mark_shadow_blue.w *= BlackandWhite(back);
        final_scope_1 = rgba_blend(final_scope_1, mark_shadow_blue);
        final_scope_1 = rgba_blend(final_scope_1, vignette);
    }

    float4 final_scope_2 = float4(0, 0, 0, 0);
    if (RETICLE_TYPE != RT_ADDITIVE && (RETICLE_TYPE == RT_GIPERON || FFP))
        final_scope_2 = rgba_blend(final_scope_2, mark_texture);
    final_scope_2 = rgba_blend(final_scope_2, mark_shadow);
    final_scope_2 = rgba_blend(final_scope_2, inside);
    if (RETICLE_TYPE != RT_SCREEN)
        final_scope_2 = rgba_blend(final_scope_2, shadow_texture);
    if (!(RETICLE_TYPE == RT_ADDITIVE || RETICLE_TYPE == RT_GIPERON || FFP))
        final_scope_2 = rgba_blend(final_scope_2, mark_texture);
    if (RETICLE_TYPE == RT_GIPERON)
        final_scope_2 = rgba_blend(final_scope_2, giperon_sfp);
    final_scope_2 = rgba_blend(final_scope_2, zoom_switch_shadow);
    final_scope_2 = rgba_blend(final_scope_2, reflections);

    float4 final_scope_3 = float4(0, 0, 0, 0);
    final_scope_3 = rgba_blend(final_scope_3, dirt);

    // Tonemapping
    if (IMAGE_TYPE == IT_THERMAL || IMAGE_TYPE == IT_THERMAL_COLOR)
        back = tonemap(back, I.v_P);
    final_scope_1.rgb = tonemap(final_scope_1.rgb, I.v_P);
    final_scope_2.rgb = tonemap(final_scope_2.rgb, I.v_P);
    final_scope_3.rgb = tonemap(final_scope_3.rgb, I.v_P);

    // Result
    float3 final_scope = lerp(back, final_scope_1.rgb, final_scope_1.a);
    if (RETICLE_TYPE == RT_ADDITIVE)
        final_scope = saturate(final_scope + mark_texture.rgb * mark_texture.a);
    final_scope = lerp(final_scope, final_scope_2.rgb, final_scope_2.a);
    final_scope += specular;
    final_scope = lerp(final_scope, final_scope_3.rgb, final_scope_3.a);
    return final_scope;
}

#endif
