// Screen space global illumination: one bounce of light from the surfaces on the screen.
// Everything here works at half resolution, combine_1 of a shader pack reads the result with ssgi_get()
#ifndef SSGI_H
#define SSGI_H

Texture2D s_ssgi; // light that arrives from other surfaces, w = how much of the sky they hide
Texture2D s_ssgi_pos; // half resolution copy of s_position

float4 ssgi_setup; // intensity, ray length, frame number, 0

static const float SSGI_HUD_DEPTH = 0.9; // closer than this is the weapon in hand

float2 ssgi_jitter() { return m_taa_jitter.xy * float2(0.5, -0.5) * pos_decompression_params2.xy; }

// Half resolution pixel -> view space
float3 ssgi_view_pos(int2 p, float z)
{
    const float2 pos2d = (p + 0.5) * 2.0 - ssgi_jitter();
    return float3(z * (pos2d * pos_decompression_params.zw - pos_decompression_params.xy), z);
}

// View space -> screen
float2 ssgi_project(float3 P)
{
    const float2 pos2d = (P.xy / P.z + pos_decompression_params.xy) / pos_decompression_params.zw + ssgi_jitter();
    return pos2d * pos_decompression_params2.zw;
}

// Result at full resolution: the 4 nearest half resolution pixels that lie on the same surface
float4 ssgi_get(float2 tc, float z, float3 N)
{
    const float2 p = tc * pos_decompression_params2.xy * 0.5 - 0.5;
    const int2 p0 = floor(p);
    const float2 f = p - p0;

    float4 sum = 0;
    float weight = 0;

    [unroll] for (int i = 0; i < 4; i++)
    {
        const int2 o = int2(i & 1, i >> 1);
        const float4 G = s_ssgi_pos.Load(int3(p0 + o, 0));

        const float2 b = lerp(1.0 - f, f, o);
        const float w = (b.x * b.y + 0.001) * (exp(-abs(G.z - z) / (0.03 * z + 0.01)) * pow(saturate(dot(gbuf_unpack_normal(G.xy), N)), 4.0) + 0.0001);

        sum += s_ssgi.Load(int3(p0 + o, 0)) * w;
        weight += w;
    }

    return sum / weight * float4(ssgi_setup.xxx, 1);
}

#endif
