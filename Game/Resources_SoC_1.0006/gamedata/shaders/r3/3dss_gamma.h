/*
    =====================================================================
    3dss_gamma.h - lens of the 3D scopes, shared by 3dss_reticle.ps, 3dss_reticle_pso.ps
    and 3dss_reticle_susat.ps.

    Ported from 3DSS for GAMMA (models_scope_reticle.ps of the GAMMA Romeo install, with its
    OWC changes), which is based on Shader 3D Scopes by LVutner and party_50:
    https://www.moddb.com/mods/stalker-anomaly/addons/shader-3d-scopes
    PiP adaptation and the PiP glass by Claude Opus 5.5 (Anthropic). With PiP the picture is the
    PiP view as rendered (its magnification is the scope's), seen through: a pincushion
    distortion, a fixed edge ring (zones that bend the light, then compress the picture toward the
    rim), chromatic aberration on the outer part, the glass transmission, and the ghost reflections
    of the light sources (sharp copies of the light opposite it, one wrapped by the edge ring into an arc).
    The glass effects end where the shadow starts.

    Everything in the glass comes from the lens geometry seen from the eye (V_tangent):
    - the exit pupil shadow: a circle projected back by the eye relief, soft edge;
    - the field stop: the reticle circle projected forward (at infinity), sharp edge;
    when the lens moves or tilts against the eye the two circles slide in opposite
    directions (soft gradient on one side, sharp crescent on the other).
    =====================================================================
*/

#ifndef S3DS_GAMMA_H
#define S3DS_GAMMA_H

#define SCOPE_PRECISION_MODE 2 // 2: the glass plane from the derivatives (0: vertex normal; GAMMA uses 1, a 0.0039 skew made for its own meshes)
#define OWC_SCOPE_FOLLOW 1 // reticle and field stop at infinity on the scope's axis
#define REFLECTIONS_FACTOR 0.0 // static environment reflection (s_reflection) on the glass; off (GAMMA: 0.3)
#define SPECULAR_FACTOR 2.0
#define S3DS_RETICLE_SATURATION 1.35 // lit reticle colours (s3ds_vivid, OWC)
#define S3DS_RETICLE_BRIGHTNESS 1.58125

#define PI 3.1415926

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
// x: r_3dss_pip_edge_width (fraction of the glass radius, 0 = off), y: r_3dss_pip_edge_strength
uniform float4 s3ds_pip_edge;
// x: r_3dss_pip_pincushion, y: r_3dss_pip_ca, z: r_3dss_pip_transmission, w: r_3dss_pip_ghost
uniform float4 s3ds_pip_glass;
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

// uv_scale: screen UV to picture UV (r_3dss_pip_res_scale with PiP, else 1)
float4 blur_sample(float2 uv, float uv_scale)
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
        color += pip_prev_sample(uv + (offsets[i] * blur_amount + dither) * uv_scale) * weights[i];
    }

    return color;
}

float3 chroma_sample(float2 lens_tc, float2 back_tc, float current_fov, float power, float uv_scale)
{
    float3 color_sum = float3(0, 0, 0);
    float3 weight_sum = float3(0, 0, 0);

    for (int i = 0; i <= 16; ++i)
    {
        float step = i / 16.0;

        float2 delta = lens_tc - 0.5;
        float zoom_multiplier = min(1, 0.004 * (180 / current_fov));
        delta = sign(delta) * pow(abs(delta), 3.5) * (2 * power + zoom_multiplier);
        float2 coord = back_tc + (step - 0.5) * delta * uv_scale;

        float3 weight = float3(step, 1.0 - abs(step + step - 1.0), 1.0 - step);
        weight = lerp(float3(0.5, 0.5, 0.5), weight, 2.0);

        float3 color = pip_prev_sample(coord).rgb;
        color_sum += color * color * weight;

        weight_sum += weight;
    }

    return max(0.0001, sqrt(color_sum / weight_sum));
}

float3 back_image_sample(float2 lens_tc, float2 back_tc, float current_fov, float power, bool blur, bool chroma, float uv_scale)
{
    if (blur)
    {
        return blur_sample(back_tc, uv_scale).rgb;
    }

    if (chroma)
    {
        return chroma_sample(lens_tc, back_tc, current_fov, power, uv_scale);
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

// ---- PiP glass ----------------------------------------------------------------------------
// The glass is seen up to its aperture: where the first shadow (the field stop, the exit pupil shadow) starts.
// Radii below are in aperture radii, so the zones never lie under the shadow gradient.
// Edge ring: the outer r_3dss_pip_edge_width of the aperture radius, in 12 zones. Each zone has a slope gain
// g (knots below): the sampled radius grows by 1 + strength * g per unit of radius. The first zones bend the
// light slightly outward (g < 0), the next ones compress the picture more and more, so it is crushed and
// wrapped around the glass right where the shadow starts. The gain is linear inside a zone, so the sampled
// radius is smooth (no step at the ring or between zones).
#define PIP_EDGE_TAPS 13
#define PIP_EDGE_DISPERSION 0.3 // colour split in the ring, as a part of its radial shift

static const float pip_edge_gain[13] = {0.0, -0.04, -0.09, -0.12, -0.12, -0.08, 0.0, 0.3, 0.8, 1.6, 3.0, 5.5, 9.0};

// shift of the sampled radius at zone position u (0..1), in ring widths (1.271 at the aperture edge)
float pip_edge_disp(float u)
{
    float x = saturate(u) * 12.0;
    float d = 0;
    [unroll] for (int i = 0; i < 12; i++)
    {
        float a = pip_edge_gain[i];
        float b = pip_edge_gain[i + 1];
        float t = saturate(x - i);
        d += a * t + 0.5 * (b - a) * t * t;
    }
    return d / 12.0;
}

// picture UV of the glass point dtc (lens UV) away from the pixel whose picture UV is scope_tc
float2 pip_glass_uv(float2 scope_tc, float2 dtc, float2 a, float2 b, float det, float uv_scale)
{
    return scope_tc + lg_pixels(dtc, a, b, det) * screen_res.zw * uv_scale;
}

// The picture at radius rho_s along dir (the pixel sits at radius rho; radii in aperture radii, ap: lens UV
// per aperture radius). spread > 0: spectral taps along the radius over that width (GAMMA's chroma weights),
// for the ring dispersion, the chromatic aberration and the footprint of a compressed pixel.
float3 pip_glass_sample(float2 scope_tc, float rho, float2 dir, float rho_s, float spread, float ap, float2 a, float2 b, float det, float uv_scale)
{
    if (spread <= 0)
        return pip_prev_sample0(pip_glass_uv(scope_tc, dir * ((rho_s - rho) * ap), a, b, det, uv_scale)).rgb;

    float3 color_sum = float3(0, 0, 0);
    float3 weight_sum = float3(0, 0, 0);
    [unroll] for (int i = 0; i < PIP_EDGE_TAPS; i++)
    {
        float step = i / (PIP_EDGE_TAPS - 1.0);
        float r = rho_s + spread * (step - 0.5);

        float3 weight = float3(step, 1.0 - abs(step + step - 1.0), 1.0 - step); // red outward, blue inward
        weight = lerp(float3(0.5, 0.5, 0.5), weight, 2.0);

        float3 color = pip_prev_sample0(pip_glass_uv(scope_tc, dir * ((r - rho) * ap), a, b, det, uv_scale)).rgb;
        color_sum += color * color * weight;
        weight_sum += weight;
    }
    return sqrt(max(0.0001, color_sum / weight_sum));
}

// Lens UV radius along the radius where a shadow's radial coordinate s reaches s0 (where the shadow starts),
// linearised at this pixel: e_len its radius (lens UV), e_px screen pixels per lens UV along the radius.
float pip_aperture(float s, float s0, float e_len, float2 e_px)
{
    float ds = dot(float2(ddx_fine(s), ddy_fine(s)), e_px);
    return ds > 1e-5 ? e_len + (s0 - s) / ds : 0.5;
}

// Ghost reflections inside the scope (r_3dss_pip_ghost): the light sources in the PiP view (lamps, fires,
// anomalies, the sun; the engine passes up to 4 with their place in the picture and their colour, see
// PipGhostLights in r2_R_calculate.cpp) are reflected back inside the scope as images of themselves, on the
// line through the centre opposite the light: a mirrored copy PIP_GHOST_SCALE as large and as far out, and a
// copy falling on the edge, stretched along it. A reflection is the light's own image, sharp: its brightest
// parts (keyed to the light's peak) within PIP_GHOST_SRC_R of it, with a small colour split. Both are seen
// through the glass like the picture (pincushion and edge ring, per colour), so the edge ring crushes the
// edge copy into an arc wrapped on the last zone before the shadow, and they lie under the shadow. The
// picture is not searched for lights: only the engine's lights are reflected, and only while in sight
// (bright where they are). A light under the centre of the reticle has no side, so its edge copy fades.
#define PIP_GHOST_SCALE 1.2 // mirrored copy: size and distance / the light's
#define PIP_GHOST_SRC_R 0.12 // part of the picture around the light that is reflected, aperture radii
#define PIP_GHOST_EDGE_D 1.06 // edge copy: distance from the centre before the edge ring, aperture radii
#define PIP_GHOST_EDGE_KT 4.0 // edge copy: magnification along the edge
#define PIP_GHOST_EDGE_KR 1.5 // edge copy: magnification across the edge
#define PIP_GHOST_DISP 0.02 // colour split of the copies (red larger)

uniform float4 s3ds_ghost_p0, s3ds_ghost_p1, s3ds_ghost_p2, s3ds_ghost_p3; // light: PiP image UV xy, weight z

// the light's own image at s (aperture radii from the centre; the light at eL, its peak brightness peak)
float3 pip_ghost_src(float2 scope_tc, float2 e_d, float2 s, float2 eL, float peak, float ap, float2 a, float2 b, float det, float uv_scale)
{
    float3 c = pip_prev_sample0(pip_glass_uv(scope_tc, s * ap - e_d, a, b, det, uv_scale)).rgb;
    float win = 1.0 - smoothstep(0.7, 1.0, length(s - eL) / PIP_GHOST_SRC_R);
    float key = smoothstep(0.55 * peak, 0.9 * peak, max(c.r, max(c.g, c.b)));
    return c * (win * key);
}

// The pixel at e_d (lens UV from the centre) shows the glass along dir at radius g_r (aperture radii, ap lens
// UV each), the colours spread over g_c (red outward), as pip_glass_sample.
float3 pip_ghost(float2 scope_tc, float2 e_d, float2 dir, float g_r, float g_c, float ap, float strength, float2 a, float2 b, float det, float uv_scale)
{
    float4 lp[4] = {s3ds_ghost_p0, s3ds_ghost_p1, s3ds_ghost_p2, s3ds_ghost_p3};
    float2 px_uv = screen_res.zw * uv_scale; // picture UV per screen pixel
    float3 gr = g_r + g_c * float3(0.5, 0.0, -0.5);
    float3 sum = float3(0, 0, 0);
    [unroll] for (int i = 0; i < 4; i++)
    {
        if (lp[i].z > 0)
        {
            // the light on the glass (aperture radii from the centre): its picture offset in pixels, to lens UV
            float2 px = (lp[i].xy - scope_tc) / px_uv;
            float2 eL = (e_d + a * px.x + b * px.y) / ap;
            float rL = length(eL);

            // in sight: the picture is bright where the light is (5 taps 3 pixels apart)
            float peak = 0;
            [unroll] for (int k = 0; k < 5; k++)
            {
                float2 o = float2(k == 1 ? 3 : (k == 2 ? -3 : 0), k == 3 ? 3 : (k == 4 ? -3 : 0));
                float3 c = pip_prev_sample0(lp[i].xy + o * px_uv).rgb;
                peak = max(peak, max(c.r, max(c.g, c.b)));
            }
            float w = lp[i].z * (1.0 - smoothstep(0.9, 1.0, rL)) * smoothstep(0.35, 0.6, peak);
            if (w > 0)
            {
                float2 eLd = eL / max(rL, 1e-5); // toward the light
                float2 t = float2(-eLd.y, eLd.x);
                float edge_w = smoothstep(0.03, 0.15, rL);
                [unroll] for (int k = 0; k < 3; k++)
                {
                    float2 q = dir * gr[k];
                    float f = 1.0 + PIP_GHOST_DISP * (1 - k);
                    float2 s1 = -q / (PIP_GHOST_SCALE * f);
                    float ang = atan2(dot(q, -t), dot(q, -eLd)); // from the point opposite the light
                    float2 s2 = eL - eLd * ((length(q) - PIP_GHOST_EDGE_D) / (PIP_GHOST_EDGE_KR * f)) + t * (ang * PIP_GHOST_EDGE_D / (PIP_GHOST_EDGE_KT * f));
                    float3 g1 = pip_ghost_src(scope_tc, e_d, s1, eL, peak, ap, a, b, det, uv_scale);
                    float3 g2 = pip_ghost_src(scope_tc, e_d, s2, eL, peak, ap, a, b, det, uv_scale);
                    sum[k] += w * (0.6 * g1[k] + edge_w * g2[k]);
                }
            }
        }
    }
    return sum * strength;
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

    // With PiP the scope's FOV is the PiP view's: a fixed zoom, the reticle at 1x of it
    float MIN_ZOOM_FOV = m_hud_params.w * 0.75;
    float MAX_ZOOM_FOV = m_hud_params.y * 0.75;
    float REFLECTION_HUE = s3ds_param_2.x;
    int MIN_ZOOM_1X = s3ds_param_2.z;
    float ZOOM_FACTOR = s3ds_param_2.w; // weapon key 3d_zoom_factor (not used with PiP)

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

    // the glass normal: the plane of the glass (mode 2, oriented like the vertex normal) or the vertex normal
    float3 lens_n = I.v_N;
#if SCOPE_PRECISION_MODE == 2
    float3 geo_n = cross(ddx(I.v_P), ddy(I.v_P));
    if (dot(geo_n, geo_n) > 1e-20)
        lens_n = normalize(geo_n) * (dot(geo_n, I.v_N) < 0 ? -1.0 : 1.0);
#endif
#if SCOPE_PRECISION_MODE == 1
    float3x3 TBN = precision_skew_frame(I.v_T, I.v_B, I.v_N);
#else
    float3x3 TBN = cotangent_frame(lens_n, I.v_P, lens_tc);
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
    float2 owc_axis = owc_axis_uv(I.v_P, I.v_T, I.v_B, lens_n, owc_axis_ok);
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

    // Back image: the scene picture around the screen centre. Without PiP (GAMMA) the main frame, zoomed by
    // IMAGE_SIZE and moved with the eye's view into the glass by IMAGE_PROJECT (3d_zoom_factor); with PiP
    // the PiP view as rendered, which is the real magnification
    float2 screen_tc = I.hpos.xy * screen_res.zw;
    float zoom = pip ? 1.0 : lerp(1, IMAGE_SIZE, m_hud_params.x);
    float shift = pip ? 0.0 : lerp(0, IMAGE_PROJECT, m_hud_params.x);
    float2 scope_tc = (1.0 / zoom) * (screen_tc.xy - 0.5) + 0.5;
    float2 v_shift = V_tangent.xy;
    v_shift.x = v_shift.x / screen_res.x * screen_res.y;
    scope_tc = scope_tc + v_shift * shift;

    // PiP scope resolution (r_3dss_pip_res_scale)
    float pip_res_scale = (pip && s3ds_pip_params.z > 0.1) ? s3ds_pip_params.z : 1.0;
    scope_tc = (scope_tc - 0.5) * pip_res_scale + 0.5;

    // PiP glass. Aperture e_ap (lens UV): along this pixel's radius, where the first shadow starts (the field
    // stop with its chromatic edge, the exit pupil shadow when drawn), at most the glass edge. Radius e_rho in
    // aperture radii (1: the shadow starts), edge ring zone position e_u (0..1 across the ring). Sampled
    // radius g_rho: pincushion (r_3dss_pip_pincushion) plus the ring shift e_disp; under the shadow it goes on
    // at slope 1. Colour spread g_spread: the ring dispersion and the chromatic aberration (r_3dss_pip_ca, outer
    // 20% of the aperture), plus the pixel footprint where there is a spread.
    float2 e_d = lens_tc - 0.5;
    float e_len = length(e_d);
    float2 e_dir = e_d / max(e_len, 1e-5);
    float2 e_px = abs(tc_det) > 1e-14 ? lg_pixels(e_dir, tc_a, tc_b, tc_det) : float2(0, 0);
    float e_ap_fs = pip_aperture(distance(reticle_lens_tc, float2(0.5, 0.5)), 0.5 - max(0.05, CHROMA_POWER * 0.5), e_len, e_px);
    float e_ap_ep = pip_aperture(distance(exit_pupil_tc, float2(0.5, 0.5)), 0.5 - SHADOW_WIDTH - 0.02 * (current_zoom - 1), e_len, e_px);
    float e_ap = 0.5;
    if (RETICLE_TYPE != RT_SCREEN)
        e_ap = min(e_ap, e_ap_fs);
    if (SETTING(SETTINGS, ST_PARALLAX_SHADOW) || m_hud_params.x < 0.5)
        e_ap = min(e_ap, e_ap_ep);
    e_ap = max(e_ap, 0.05);
    float e_rho = e_len / e_ap;
    float e_in = min(e_rho, 1.0);
    float e_w = s3ds_pip_edge.x;
    float e_u = e_w > 0.001 ? saturate((e_rho - (1.0 - e_w)) / e_w) : 0.0;
    float e_disp = pip_edge_disp(e_u) * e_w * s3ds_pip_edge.y;
    float g_rho = e_in * (1.0 - s3ds_pip_glass.x * e_in * e_in) + e_disp + max(e_rho - 1.0, 0.0);
    float g_fp = fwidth(g_rho);
    float g_color = e_disp * PIP_EDGE_DISPERSION + 2.0 * s3ds_pip_glass.y * smoothstep(0.8, 0.95, e_in);
    float g_spread = g_color > 0.0001 ? g_color + g_fp : 0.0;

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
            back = pip_glass_sample(scope_tc, e_rho, e_dir, g_rho, g_spread, e_ap, tc_a, tc_b, tc_det, pip_res_scale);
            back *= pow(saturate(s3ds_pip_glass.z), 1.0 / 2.2); // transmission (light), on the gamma-encoded picture
            if (s3ds_pip_glass.w > 0)
                back += pip_ghost(scope_tc, e_d, e_dir, g_rho, g_color, e_ap, s3ds_pip_glass.w, tc_a, tc_b, tc_det, pip_res_scale);
        }
        else
            back = back_image_sample(lens_tc, scope_tc, ogse_c_screen.x, CHROMA_POWER, blur, SETTING(SETTINGS, ST_CHROMATISM), pip_res_scale);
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
