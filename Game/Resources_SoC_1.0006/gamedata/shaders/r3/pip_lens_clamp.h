#ifndef PIP_LENS_CLAMP_H
#define PIP_LENS_CLAMP_H

// PiP lens clamp (r_3dss_pip_opt_lens_bounds): the PiP render-target UV rect rendered by
// a completed tight PiP pass this frame, half-texel inset by the engine.
// u1 < u0 means the tight path did not run (cvar 0, formula frame, skipped PiP pass,
// legacy lens): every helper below is a no-op then and the shader samples exactly as
// before the clamp existed. Include this header AFTER the s_prev_frame / sampler
// declarations. Route every read of the PiP texture (s_prev_frame) through
// pip_prev_sample / pip_prev_sample0: where the clamp is active they use a dedicated
// linear clamp-addressed sampler at mip 0 (the shared smp_base wraps and filters
// anisotropically, so its taps can land outside the clamped rect and read stale pixels
// under combine_direct); where it is inactive they keep the old sampler and call.
// Mod reticle shaders that sample the PiP target must do the same (declare smp_rtlinear
// with shader:dx10sampler in the .s file).
uniform float4 pip_lens_clamp_rect;

bool pip_clamp_active()
{
    return pip_lens_clamp_rect.z >= pip_lens_clamp_rect.x;
}

float2 pip_sample_uv(float2 uv)
{
    if (!pip_clamp_active())
        return uv;
    return clamp(uv, pip_lens_clamp_rect.xy, pip_lens_clamp_rect.zw);
}

float4 pip_prev_sample(float2 uv)
{
    if (!pip_clamp_active())
        return s_prev_frame.Sample(smp_base, uv);
    return s_prev_frame.SampleLevel(smp_rtlinear, clamp(uv, pip_lens_clamp_rect.xy, pip_lens_clamp_rect.zw), 0);
}

float4 pip_prev_sample0(float2 uv)
{
    if (!pip_clamp_active())
        return s_prev_frame.SampleLevel(smp_base, uv, 0);
    return s_prev_frame.SampleLevel(smp_rtlinear, clamp(uv, pip_lens_clamp_rect.xy, pip_lens_clamp_rect.zw), 0);
}

#endif
