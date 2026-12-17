#ifndef PIP_EXIT_PUPIL_H
#define PIP_EXIT_PUPIL_H
// Exit-pupil model of the True PiP lens (r_3dss_pip_pupil_model, config pip_optics.ltx).
// Written after the mechanism of xray-monolith-bodycam's PiP optics. The scope's exit pupil and
// the eye's pupil are two discs. The engine measures how far the eye sits off the optical axis on
// the eye-relief plane and lets the eye re-centre slowly; what the eye has not caught up with
// (pip_pupil_a.xy) separates the discs. Each lens point gets the share of the eye pupil that its
// field-shifted exit pupil still covers, relative to a centred eye: small offsets leave the centre
// clear and darken the edge, large ones darken the whole lens. A thin tube ring stays at the edge.
// Needs s_tonemap (common.h) for the eye pupil.

uniform float4 pip_pupil_a; // xy: eye offset the eye has not re-centred [mm, lens u/v], z: exit pupil radius [mm], w: 1 = on
uniform float4 pip_pupil_b; // x: field decentre scale, y: tube amount, z: tube edge softness, w: eye pupil [mm] (0 = from brightness)
uniform float4 pip_pupil_c; // luminance pass constants: x middle grey, y amount, z floor

bool pip_exit_pupil_on() { return pip_pupil_a.w > 0.5; }

// Eye pupil diameter [mm]: the Moon-Spencer response to the brightness the main view is adapted to,
// with the reference mod's day/night anchors (adapted 0.28 = 2500 cd/m2, 0.044 = 0.25 cd/m2).
float pip_eye_pupil_mm()
{
    if (pip_pupil_b.w > 0.0)
        return pip_pupil_b.w;
    float candela = 2500.0;
    const float scale = s_tonemap.Load(int3(0, 0, 0)).x;
    if (pip_pupil_c.y > 0.0 && scale > 1e-6)
    {
        const float adapted = max((pip_pupil_c.x / scale - pip_pupil_c.z) / pip_pupil_c.y, 1e-6);
        const float k = log(0.25 / 2500.0) / log(0.044 / 0.28);
        candela = 2500.0 * pow(adapted / 0.28, k);
    }
    return clamp(4.9 - 3.0 * tanh(0.4 * log10(max(candela, 1e-4))), 2.0, 8.0);
}

// Share of the smaller of two discs (radii ra, rb) covered by their overlap at centre distance d.
float pip_disc_overlap(float d, float ra, float rb)
{
    const float rs = min(ra, rb);
    if (d <= max(ra, rb) - rs)
        return 1.0;
    if (d >= ra + rb)
        return 0.0;
    const float d2 = d * d, ra2 = ra * ra, rb2 = rb * rb;
    const float a = acos(clamp((d2 + ra2 - rb2) / (2.0 * d * ra), -1.0, 1.0));
    const float b = acos(clamp((d2 + rb2 - ra2) / (2.0 * d * rb), -1.0, 1.0));
    const float k = max((ra + rb - d) * (d + ra - rb) * (d - ra + rb) * (d + ra + rb), 0.0);
    return saturate((ra2 * a + rb2 * b - 0.5 * sqrt(k)) / (3.14159265 * rs * rs));
}

// Light passed at a lens point (1 = full image).
float pip_exit_pupil_transmission(float2 lens_tc)
{
    const float2 eye = pip_pupil_a.xy;
    const float exit_r = pip_pupil_a.z;
    if (dot(eye, eye) <= 1e-8 || exit_r <= 1e-4)
        return 1.0;
    const float eye_r = 0.5 * pip_eye_pupil_mm();
    // The field decentre stays small enough that a centred eye keeps the discs overlapping.
    const float cap = (abs(exit_r - eye_r) + 0.5 * min(exit_r, eye_r)) / max(1.41421356 * exit_r, 1e-3);
    const float2 field_offset = (lens_tc - 0.5) * 2.0 * exit_r * min(max(pip_pupil_b.x, 0.0), cap);
    const float aligned = pip_disc_overlap(length(field_offset), exit_r, eye_r);
    const float shifted = pip_disc_overlap(length(field_offset - eye), exit_r, eye_r);
    // Relative to a centred eye while that still sees the point; past the design field the plain overlap.
    return lerp(shifted, saturate(shifted / max(aligned, 1e-3)), smoothstep(0.0, 0.25, aligned));
}

// Black shadow layer for rgba_blend: the tube ring and the exit-pupil loss together.
// Call at the top level of main (it takes fwidth).
float4 pip_exit_pupil_shadow(float2 lens_tc)
{
    const float r = distance(lens_tc, float2(0.5, 0.5));
    const float r_fw = fwidth(r);
    float tube = 0.0;
    const float width = min(0.15 * max(pip_pupil_b.y, 0.0), 0.09);
    if (width > 1e-4)
    {
        const float feather = max(pip_pupil_b.z, max(r_fw * 1.5, 0.0005));
        tube = smoothstep(0.5 - width - feather, 0.5 - width, r);
    }
    return float4(0.0, 0.0, 0.0, saturate(1.0 - (1.0 - tube) * pip_exit_pupil_transmission(lens_tc)));
}

// g_ads_follow (engine PipScopeAxis_GetConstant): xy = the weapon axis point on the screen minus the screen centre
// (texture units), z = 1 when on. The scope image and the reticle sit at infinity, so they are registered on that
// point; the glass edge and the pupil shadow stay on the lens.
uniform float4 pip_axis;

// The screen point the scope image is magnified about.
float2 pip_axis_tc()
{
    return 0.5 + pip_axis.xy;
}

// Lens coordinates of the reticle at infinity: lens_tc carried so that its centre lands on the axis point
// (lens_dx / lens_dy = ddx / ddy of lens_tc, taken outside any branch; pixel = SV_Position.xy).
float2 pip_axis_reticle_tc(float2 lens_tc, float2 lens_dx, float2 lens_dy, float2 pixel)
{
    if (pip_axis.z < 0.5)
        return lens_tc;
    const float2 d = pixel - pip_axis_tc() * screen_res.xy;
    return 0.5 + lens_dx * d.x + lens_dy * d.y;
}
#endif
