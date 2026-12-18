#ifndef PIP_GLASS_H
#define PIP_GLASS_H
// The glass of a True PiP scope (r_3dss_pip_glass, branch scope-axis-redone-2): the lens effects of the Slop-Ray and
// Bodycam mods, written anew for this engine; none of their code or recorded data is used. Once per frame the engine
// filters the scope image into a blurred half-size copy (s_pip_glass, CRenderTarget::phase_pip_glass_filter); the
// glow and its dispersion, the ghosts, the glass seen from the hip, the lit dirt and the tube light read it. Glass
// reflections are not part of this file. Include after pip_lens_clamp.h and pip_exit_pupil.h.
// q: lens point in glass radii from the lens centre, along lens_tc (q = (lens_tc - 0.5) * 2).

Texture2D s_pip_glass;
uniform float4 pip_glass_a; // x: 1 = on, y: transmission, z: saturation, w: hue shift [turns]
uniform float4 pip_glass_b; // x: twilight dimming, y: zoom vignette opacity, z: its width at the lowest zoom, w: at the highest
uniform float4 pip_glass_c; // x: field stop radius, y: lens edge width, z: distortion, w: distortion start radius
uniform float4 pip_glass_d; // x: chromatic aberration, y: glow, z: glow threshold, w: dispersion
uniform float4 pip_glass_e; // x: ghosts, y: dirt, z: blur from the hip, w: tube light
uniform float4 pip_glass_f; // x: rain on the objective

bool pip_glass_on() { return pip_glass_a.x > 0.5; }

// A lens_tc step as a screen pixel step (a = ddx(lens_tc), b = ddy(lens_tc), det their determinant).
float2 pip_glass_px(float2 dtc, float2 a, float2 b, float det)
{
    return float2(b.y * dtc.x - b.x * dtc.y, -a.y * dtc.x + a.x * dtc.y) / det;
}

// The scope image point seen at q + dq instead of q: scope_tc moved by dq (glass radii); uv_scale = scope_tc per
// screen uv (PiP resolution / zoom).
float2 pip_glass_shift(float2 scope_tc, float2 dq, float uv_scale, float2 a, float2 b, float det)
{
    return scope_tc + uv_scale * pip_glass_px(dq * 0.5, a, b, det) * screen_res.zw;
}

float3 pip_glass_blurred(float2 scope_tc)
{
    return s_pip_glass.SampleLevel(smp_rtlinear, pip_sample_uv(scope_tc), 0).rgb;
}

// Distortion: from the start radius on the image is pulled in (> 0) or pushed out (< 0); the centre and the rim stay.
// d r'/d r = 1 + 2 a (2u - 3u^2) stays above 0.6 for |a| <= 0.2, so the image never folds.
float2 pip_glass_warp(float2 q)
{
    const float a = clamp(pip_glass_c.z, -0.2, 0.2);
    const float s = clamp(pip_glass_c.w, 0.0, 0.95);
    const float r = length(q);
    if (abs(a) < 1e-5 || r <= s || r < 1e-5)
        return q;
    const float u = saturate((r - s) / (1.0 - s));
    return q * (1.0 + 2.0 * a * (1.0 - s) * u * u * (1.0 - u) / r);
}

// Rain on the objective (rain_params.x = rain density): drops come and go on a grid over the glass, each its own
// size and life. Out of focus, a drop shows a soft, displaced and blurred patch of the image. xy: displacement in
// glass radii, z: how much the drop covers.
float3 pip_glass_rain(float2 q)
{
    const float density = saturate(rain_params.x) * max(pip_glass_f.x, 0.0);
    if (density < 0.01)
        return 0;
    const float cells = 6.0;
    const float2 g = (q * 0.5 + 0.5) * cells;
    float3 res = 0;
    [unroll] for (int j = -1; j <= 1; ++j)
        [unroll] for (int i = -1; i <= 1; ++i)
        {
            const float2 cell = floor(g) + float2(i, j);
            const float h1 = frac(sin(dot(cell, float2(12.9898, 78.233))) * 43758.5453);
            const float h2 = frac(sin(dot(cell, float2(39.3467, 11.135))) * 24634.6345);
            const float h3 = frac(sin(dot(cell, float2(73.156, 52.235))) * 15731.7432);
            const float life = frac(timers.x * (0.04 + 0.05 * h3) + h1);
            if (h2 > density * 0.85)
                continue;
            const float fade = smoothstep(0.0, 0.08, life) * (1.0 - smoothstep(0.6, 1.0, life));
            const float2 c = (cell + 0.25 + 0.5 * float2(h1, h3)) / cells * 2.0 - 1.0;
            const float rad = (0.05 + 0.07 * h2 / max(density, 0.01)) * (0.8 + 0.4 * life);
            const float2 d = (q - c) / rad;
            const float dd = dot(d, d);
            if (dd >= 1.0)
                continue;
            const float m = (1.0 - smoothstep(0.55, 1.0, sqrt(dd))) * fade;
            res.xy -= d * sqrt(1.0 - dd) * rad * 0.6 * m;
            res.z = max(res.z, m);
        }
    return res;
}

// The image through the glass at q: distortion, lateral chromatic aberration growing with the zoom, rain, and the
// blur of a glass the eye does not focus on (hip, aim = m_hud_params.x).
float3 pip_glass_image(float2 scope_tc, float2 q, float zoom, float aim, float uv_scale, float2 a, float2 b, float det)
{
    if (abs(det) < 1e-14)
        return pip_prev_sample(scope_tc).rgb;
    const float3 rain = pip_glass_rain(q);
    const float2 qw = pip_glass_warp(q) + rain.xy;
    // red seen a little farther out than green, blue a little nearer: up to ~0.15% of the radius per zoom step
    const float ca = max(pip_glass_d.x, 0.0) * 0.0015 * max(zoom, 1.0) * dot(q, q);
    const float2 tc_g = pip_glass_shift(scope_tc, qw - q, uv_scale, a, b, det);
    float3 img;
    img.r = pip_prev_sample(pip_glass_shift(scope_tc, qw * (1.0 + ca) - q, uv_scale, a, b, det)).r;
    img.g = pip_prev_sample(tc_g).g;
    img.b = pip_prev_sample(pip_glass_shift(scope_tc, qw * (1.0 - ca) - q, uv_scale, a, b, det)).b;
    const float hip = saturate(1.0 - aim) * saturate(pip_glass_e.z);
    const float soft = max(hip, 0.7 * rain.z);
    if (soft > 0.001)
        img = lerp(img, pip_glass_blurred(tc_g), soft);
    return img;
}

// Glow of the bright parts of the image with its dispersion (colour fringes running out from the lens centre), and
// ghosts: the bright parts again, mirrored through the centre and defocused, as the glass surfaces reflect them back.
float3 pip_glass_glow(float2 scope_tc, float2 q, float uv_scale, float2 a, float2 b, float det)
{
    if (abs(det) < 1e-14)
        return 0;
    const float thr = max(pip_glass_d.z, 0.0);
    float3 res = 0;
    const float glow = max(pip_glass_d.y, 0.0);
    if (glow > 0.001)
    {
        const float k = 0.05 * max(pip_glass_d.w, 0.0);
        const float2 tc_r = pip_glass_shift(scope_tc, q * k, uv_scale, a, b, det);
        const float2 tc_b = pip_glass_shift(scope_tc, -q * k, uv_scale, a, b, det);
        float3 c = float3(pip_glass_blurred(tc_r).r, pip_glass_blurred(scope_tc).g, pip_glass_blurred(tc_b).b);
        // a wider halo around the blurred one
        static const float2 ring[6] = {float2(1, 0), float2(0.5, 0.866), float2(-0.5, 0.866), float2(-1, 0), float2(-0.5, -0.866), float2(0.5, -0.866)};
        float3 halo = 0;
        [unroll] for (int i = 0; i < 6; ++i)
            halo += pip_glass_blurred(pip_glass_shift(scope_tc, ring[i] * 0.12, uv_scale, a, b, det));
        c = 0.6 * c + 0.4 * halo / 6.0;
        res += glow * 0.35 * max(c - thr, 0.0);
    }
    const float ghosts = max(pip_glass_e.x, 0.0);
    if (ghosts > 0.001)
    {
        // scale through the centre, tint of the coating
        static const float3 g_s = float3(-0.45, -1.2, 0.3);
        static const float3 g_tint[3] = {float3(0.35, 0.55, 0.45), float3(0.5, 0.35, 0.6), float3(0.6, 0.5, 0.3)};
        [unroll] for (int i = 0; i < 3; ++i)
        {
            const float2 qg = q * g_s[i];
            if (dot(qg, qg) > 1.0)
                continue;
            const float3 c = pip_glass_blurred(pip_glass_shift(scope_tc, qg - q, uv_scale, a, b, det));
            res += ghosts * 0.12 * g_tint[i] * max(c - thr, 0.0) * (1.0 - smoothstep(0.6, 1.0, length(qg)));
        }
    }
    return res;
}

// Transmission, saturation and hue of the glass, and the twilight dimming: in the dark the eye's pupil grows past the
// exit pupil and the image gets the share (exit / eye)^2 of the light, down to 60% (the eye adapts the rest).
float3 pip_glass_tint(float3 c)
{
    c *= pow(saturate(pip_glass_a.y), 1.0 / 2.2); // the image here is display-referred
    const float lum = dot(c, float3(0.2126, 0.7152, 0.0722));
    c = max(lerp(lum, c, max(pip_glass_a.z, 0.0)), 0.0);
    if (abs(pip_glass_a.w) > 1e-4)
    {
        // hue turned about the grey axis
        const float ang = pip_glass_a.w * 6.2831853;
        const float3 k = float3(0.57735, 0.57735, 0.57735);
        c = c * cos(ang) + cross(k, c) * sin(ang) + k * dot(k, c) * (1.0 - cos(ang));
        c = max(c, 0.0);
    }
    if (pip_exit_pupil_on() && pip_glass_b.x > 0.0)
    {
        const float k = saturate(2.0 * pip_pupil_a.z / max(pip_eye_pupil_mm(), 1e-3));
        c *= lerp(1.0, max(k * k, 0.6), saturate(pip_glass_b.x));
    }
    return c;
}

// Darkness over the image at radius r (glass radii): the zoom vignette, wider at a higher zoom of the scope's own range
// (zoom_part 0..1), and the field stop, an edge softened by the viewing aperture (the exit pupil, at most the eye's).
float pip_glass_dark(float r, float zoom_part)
{
    const float width = lerp(pip_glass_b.z, pip_glass_b.w, saturate(zoom_part));
    float v = (width > 1e-4) ? saturate(pip_glass_b.y) * smoothstep(1.0 - width, 1.0, r) : 0.0;
    const float stop = pip_glass_c.x;
    if (stop > 0.05)
    {
        const float aperture = pip_exit_pupil_on() ? min(2.0 * pip_pupil_a.z, pip_eye_pupil_mm()) : 4.0;
        const float w = 0.004 + 0.005 * aperture;
        v = max(v, smoothstep(stop - w, stop + w, r));
    }
    return v;
}

// The lens edge: the blackened rim of the eyepiece glass, over the reticle. Alpha over the lens at r (glass radii).
float pip_glass_edge(float r, float r_fw)
{
    const float w = max(pip_glass_c.y, 0.0);
    if (w < 1e-4)
        return 0;
    const float fw = max(r_fw, 1e-4);
    return smoothstep(1.0 - w - fw, 1.0 - w + fw, r);
}

// Light the dirt on the glass scatters back to the eye from the bright image near it (display-referred, times the dirt
// coverage); the coverage itself is the 3DSS dirt of the scope times pip_glass_e.y.
float3 pip_glass_dirt_light(float2 scope_tc)
{
    const float3 near = pip_glass_blurred(scope_tc);
    const float lum = dot(near, float3(0.2126, 0.7152, 0.0722));
    return near * 1.5 * smoothstep(0.35, 1.2, lum);
}

// The inside of the tube where the exit pupil leaves the glass dark: a dark wall, lit a little by the light the
// objective lets in (the blurred image at the lens centre) and by an illuminated reticle.
float3 pip_glass_tube(float3 reticle_light)
{
    const float3 inlet = pip_glass_blurred(float2(0.5, 0.5));
    return max(pip_glass_e.w, 0.0) * 0.06 * (inlet + 0.5 * reticle_light);
}
#endif
