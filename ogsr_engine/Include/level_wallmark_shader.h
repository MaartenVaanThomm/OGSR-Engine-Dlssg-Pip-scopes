#pragma once

// N7 level wallmarks: independently implemented from the measured R4
// wmark/simple input contract. No original shader text is copied.
// Author - mai-code-2 (GitHub Copilot, T3 Code).

#include <cstdint>

namespace level_wallmark
{

struct Constants
{
    float viewProjection[16];
    float eye[4];
    float direction[4];
};
static_assert(sizeof(Constants) == 96,
    "wallmark constants must contain six float4 rows");

inline constexpr char source[] = R"(
cbuffer WallmarkConstants : register(b0)
{
    row_major float4x4 viewProjection;
    float4 eye;
    float4 direction;
};

Texture2D baseTexture : register(t0);
Texture2D<uint> idTexture : register(t1);
SamplerState smp_rtlinear : register(s0);

struct VSInput
{
    float3 position : POSITION0;
    float4 normal : NORMAL0;
    float4 tangent : TANGENT0;
    float4 binormal : BINORMAL0;
    int2 texcoord : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
};

float3 finiteNormalize(float3 value, float3 fallback)
{
    precise float lengthSquared = dot(value, value);
    float3 result = fallback;
    [branch] if (isfinite(lengthSquared) &&
        lengthSquared > 0.000000000001f)
    {
        precise float inverseLength = rsqrt(lengthSquared);
        precise float3 candidate = value * inverseLength;
        [branch] if (all(isfinite(candidate)))
            result = candidate;
    }
    return result;
}

VSOutput VSMain(VSInput input)
{
    VSOutput output;
#ifdef R4_NORMAL_ORDER
    // R4 wmark.vs shifts along the packed normal without the D3DCOLOR swizzle.
    precise float3 normal = 2.0f * input.normal.rgb - 1.0f;
#else
    precise float3 normal = 2.0f * input.normal.bgr - 1.0f;
#endif
    precise float distanceFromEye = distance(eye.xyz, input.position);
    if (!isfinite(distanceFromEye))
        distanceFromEye = 0.0f;
    precise float3 shifted =
        input.position + normal * 0.007f;
    precise float3 viewDirection =
        finiteNormalize(shifted - eye.xyz, direction.xyz);
    precise float3 projectionDirection =
        finiteNormalize(direction.xyz + viewDirection, direction.xyz);
    precise float shift =
        lerp(0.003f, 0.011f, distanceFromEye);
    shifted -= projectionDirection * shift;
    output.position =
        mul(float4(shifted, 1.0f), viewProjection);
    output.texcoord =
        (float2(input.texcoord) +
            float2(input.tangent.w, input.binormal.w)) / 1024.0f;
    return output;
}

float4 PSMain(VSOutput input) : SV_Target
{
    int3 pixel = int3(int2(input.position.xy), 0);
    float4 color = baseTexture.Sample(smp_rtlinear, input.texcoord);
    if (idTexture.Load(pixel).r == 0u)
        discard;
    return color;
}
)";

} // namespace level_wallmark
