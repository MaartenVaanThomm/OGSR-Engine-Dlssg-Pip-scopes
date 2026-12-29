// R4's accum_volumetric_sun.vs/.ps for native D3D12: the volumetric sun marched through the far
// cascade, written raw (R4 generic2) for the volumetric combine.
//
// Author: Claude Sonnet 5.6 (W1).
#pragma once

namespace level_sun_volume_shader
{
inline constexpr char source[] = R"(
cbuffer SunVolume : register(b0)
{
    float4 gCorners[8];              // view space
    row_major float4x4 gProjection;  // the lighting projection, with its jitter
    row_major float4x4 gShadow;      // view to the far cascade's UV and depth
    float4 gSunDirection;            // view space
    float4 gSunColor;
    float4 gParams;                  // intensity, fog offset, fog scale, unused
    float4 gSize;                    // width, height
};
Texture2D<float4> gPosition : register(t0);
Texture2D<float> gShadowMap : register(t1);
SamplerComparisonState gCompare : register(s0);

static const uint kIndex[36] = {
    3, 2, 1, 3, 1, 0, 7, 6, 5, 5, 6, 4, 3, 5, 2, 4, 2, 5,
    1, 6, 7, 7, 0, 1, 5, 3, 0, 7, 5, 0, 1, 4, 6, 2, 4, 1 };

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    float4 position = mul(float4(gCorners[kIndex[id]].xyz, 1.0f), gProjection);
    // R4 has no depth test here and keeps the volume inside the clip range.
    position.z = position.w * 0.5f;
    return position;
}

// R4's jitter0 is a random 64x64 texture drawn anew on every start, read as SNORM: -1 to 1
// (level_post_shafts::snormByte).
float Jitter(float2 at)
{
    uint2 cell = uint2(at) & 63u;
    uint h = cell.x * 1973u + cell.y * 9277u + 26699u;
    h = (h ^ (h >> 13)) * 1274126177u;
    int byte = int(h >> 24);
    if (byte > 127)
        byte -= 256;
    return max(float(byte) / 127.0f, -1.0f);
}

float Shadow(float4 current)
{
    return gShadowMap.SampleCmpLevelZero(gCompare, current.xy / current.w, current.z / current.w);
}

float4 PSMain(float4 hpos : SV_Position) : SV_Target
{
    float2 tc = hpos.xy / gSize.xy;
    float depth = gPosition.Load(int3(hpos.xy, 0)).z;
    float2 ndc = float2(tc.x, 1.0f - tc.y) * 2.0f - 1.0f;
    float3 P = float3((ndc.x * depth - depth * gProjection[2][0] - gProjection[3][0]) / gProjection[0][0],
        (ndc.y * depth - depth * gProjection[2][1] - gProjection[3][1]) / gProjection[1][1], depth);
    if (depth <= 0.0f)
        P = 0.0f;

    // screen_res.x for both axes, as R4 has it.
    float coeff = (RAY_SAMPLES - Jitter(tc * gSize.x)) / (RAY_SAMPLES * RAY_SAMPLES);
    float3 direction = P * coeff;
    float deltaDepth = direction.z;
    float4 current = mul(float4(P, 1.0f), gShadow);
    float4 delta = mul(float4(direction, 0.0f), gShadow);

    float res = 0.0f;
    float maxDensity = gParams.x;
    float density = maxDensity / RAY_SAMPLES;
    density *= saturate(depth * 0.8f);
    if (depth < 0.0001f)
        res = maxDensity;

    [unroll] for (int i = 0; i < RAY_SAMPLES; ++i)
    {
        if (current.x >= 0 && current.x <= 1 && current.y >= 0 && current.y <= 1)
        {
            if (depth > 0.1f)
                res += density * Shadow(current);
        }
        depth -= deltaDepth;
        current -= delta;
    }

    float saturation = 0.80f * (0.5f * -gSunDirection.z + 0.5f) + 0.20f;
    res *= saturation;
    float fog = saturate(length(P) * gParams.z + gParams.y);
    float3 color = gSunColor.rgb;
    return float4(lerp(color * maxDensity * saturation, color * res, 1.0f - fog * fog), 1.0f);
}
)";
}
