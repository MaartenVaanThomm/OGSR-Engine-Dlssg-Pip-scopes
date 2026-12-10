#ifndef PIP_LENS_CLAMP_H
#define PIP_LENS_CLAMP_H

// PiP lens clamp (r_3dss_pip_opt_lens_bounds S1): the PiP render-target UV rect that was
// actually rendered this frame (the tight scissor rect on tight frames, the full PiP
// rect on formula frames and at cvar 0), half-texel inset by the engine. Route every
// read of the PiP texture (s_prev_frame) through pip_sample_uv so no tap samples outside
// the rendered area: unrendered texels are stale, while clamped edge texels only repeat
// the nearest rendered pixel. Mod reticle shaders that sample the PiP target must use
// this helper too; without it they rely on the wider CPU bounds.
uniform float4 pip_lens_clamp_rect;

float2 pip_sample_uv(float2 uv)
{
    return clamp(uv, pip_lens_clamp_rect.xy, pip_lens_clamp_rect.zw);
}

#endif
