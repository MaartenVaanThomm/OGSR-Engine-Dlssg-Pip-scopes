// Screen space global illumination: one bounce of light from the surfaces on the screen.
// Everything here works at half resolution, combine_1 of a shader pack reads the result with ssgi_get()
#ifndef SSGI_H
#define SSGI_H

Texture2D s_ssgi; // light that arrives from other surfaces, w = how much of the sky they hide
Texture2D s_ssgi_pos; // half resolution copy of s_position, w = 1 for the weapon in hand, or one of these:
#define SSGI_TREE 0.5
#define SSGI_GRASS 0.25
bool ssgi_is_plant(float w) { return w > 0.0 && w <= SSGI_TREE; }

float4 ssgi_setup; // intensity, ray length, frame number, strength of the occlusion
float4 leaf_depth; // x = r_leaf_depth

#ifdef SSGI_PIP
// The view through the scope has no motion vectors: a place is found where the camera of its last frame saw it
float4x4 m_ssgi_prev;
float4 ssgi_scope; // x = part of the frames before in the mix, y = 0 when there is no frame before
#else
Texture2D s_velocity;
#endif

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

// Where the same place was on the screen in the previous frame
float2 ssgi_prev_uv(float2 uv, float z)
{
#ifdef SSGI_PIP
    const float2 pos2d = uv * pos_decompression_params2.xy;
    const float4 P = mul(m_ssgi_prev, float4(z * (pos2d * pos_decompression_params.zw - pos_decompression_params.xy), z, 1.0));
    return P.xy / P.w * float2(0.5, -0.5) + 0.5;
#else
    return uv - s_velocity.SampleLevel(smp_nofilter, uv, 0).xy * float2(0.5, -0.5);
#endif
}

float ssgi_depth_weight(float z0, float z) { return exp(-abs(z0 - z) / (0.03 * z + 0.01)); }

// Result at full resolution: the 4 nearest half resolution pixels that lie on the same surface.
// Plants with r_leaf_depth: every leaf faces another way, so the shade follows the clumps of the crown instead of single leaves.
// plant: 0 to 1, how much of that. tree: the rays already saw the clumps, up to 1 the shade needs no more strength
float4 ssgi_get(float2 tc, float z, float3 N, float plant = 0.0, bool tree = false)
{
    const float depth = plant * leaf_depth.x;
    const float power = tree ? max(depth, 1.0) : 1.0 + 0.5 * depth;
    const float clump = saturate(depth);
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
        const float w = (b.x * b.y + 0.001) * (ssgi_depth_weight(G.z, z) * lerp(pow(saturate(dot(gbuf_unpack_normal(G.xy), N)), 4.0), 1.0, clump) + 0.0001);

        sum += s_ssgi.Load(int3(p0 + o, 0)) * w;
        weight += w;
    }

    sum *= ssgi_setup.xxxw / weight;

    return float4(sum.rgb * (1.0 - clump), 1.0 - pow(saturate(1.0 - sum.w), power));
}

#endif
