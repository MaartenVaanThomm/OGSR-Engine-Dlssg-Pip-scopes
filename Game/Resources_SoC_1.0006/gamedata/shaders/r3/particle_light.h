// Light on smoke and dust (r_smoke_light), see CParticleEffect::SetLight
#ifndef PARTICLE_LIGHT_H
#define PARTICLE_LIGHT_H

uniform float4 particle_light; // x: r_smoke_light, y: sun, z: sky, w: ambient at the place of the effect
uniform float4 particle_lamps[12]; // 4 lamps: position and 1 / range^2; colour and cosine of the half of the cone, -2 = all around; direction

// Light of the nearest lamps
float3 particle_lamp_light(float3 pos_w)
{
    float3 light = 0.0;
    [unroll] for (int i = 0; i < 4; i++)
    {
        const float3 to = pos_w - particle_lamps[i * 3].xyz;
        const float d2 = dot(to, to);
        const float c = particle_lamps[i * 3 + 1].w;
        const float cone = c < -1.5 ? 1.0 : smoothstep(c, lerp(c, 1.0, 0.4), dot(to, particle_lamps[i * 3 + 2].xyz) / sqrt(d2 + 1e-4));
        light += particle_lamps[i * 3 + 1].rgb * saturate(1.0 - d2 * particle_lamps[i * 3].w) * cone;
    }
    return light * 0.6; // a cloud takes light from all sides, less than a wall that faces the lamp
}

#ifdef PARTICLE_LIGHT_PS
TextureCube env_s0;
TextureCube env_s1;

// Colour of smoke in the light of its place
float3 particle_lit(float3 color, float3 lamps)
{
    float3 sky = 4.0 * L_hemi_color.rgb * lerp(env_s0.SampleLevel(smp_rtlinear, float3(0, 1, 0), 0).rgb, env_s1.SampleLevel(smp_rtlinear, float3(0, 1, 0), 0).rgb, L_ambient.w);
    return color * (sky * sky * particle_light.z + L_ambient.rgb * particle_light.w + L_sun_color.rgb * 0.5 * particle_light.y + lamps);
}

// How much of that light to use. Fire, sparks and anomalies among such particles shine by themselves: they are bright and have a strong colour
float particle_lit_amount(float3 color)
{
    const float high = max(color.r, max(color.g, color.b));
    const float saturation = (high - min(color.r, min(color.g, color.b))) / max(high, 0.01);
    return particle_light.x * (1.0 - smoothstep(0.45, 0.7, high) * smoothstep(0.4, 0.65, saturation));
}
#endif

#endif
