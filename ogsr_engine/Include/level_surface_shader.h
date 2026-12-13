#pragma once

#include <cstddef>
#include <cstdint>

namespace level_surface
{

inline constexpr char source[] = R"(
cbuffer LevelConstants : register(b0)
{
    row_major float4x4 vp;
    uint visual;
    uint material;
    uint kind;
    float scale;
    float alphaRef;
    float3 pad;
};

Texture2D baseTexture : register(t0);
Texture2D maskTexture : register(t1);
Texture2D detailRTexture : register(t2);
Texture2D detailGTexture : register(t3);
Texture2D detailBTexture : register(t4);
Texture2D detailATexture : register(t5);
SamplerState smp_base : register(s0);

struct VSInput
{
    float3 position : POSITION0;
    float4 tangent : TANGENT0;
    float4 binormal : BINORMAL0;
    int2 texcoord : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD1;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    output.position = mul(float4(input.position, 1.0f), vp);
    output.texcoord =
        (float2(input.texcoord) + float2(input.tangent.w, input.binormal.w)) / 1024.0f;
    return output;
}

struct VSTreeInput
{
    float3 position : POSITION0;
    int4 texcoord : TEXCOORD0;
    float4 instance0 : TEXCOORD1;
    float4 instance1 : TEXCOORD2;
    float4 instance2 : TEXCOORD3;
    float4 instance3 : TEXCOORD4;
};

VSOutput VSTree(VSTreeInput input)
{
    VSOutput output;
    precise float4 position = float4(input.position, 1.0f);
    precise float3 instancePosition = float3(
        dot(input.instance0, position),
        dot(input.instance1, position),
        dot(input.instance2, position));
    precise float2 texcoord = float2(input.texcoord.xy) * input.instance3.xy;
    output.position = mul(float4(instancePosition, 1.0f), vp);
    output.texcoord = texcoord;
    return output;
}

struct PSOutput
{
    uint id : SV_Target0;
    precise float4 color : SV_Target1;
};

PSOutput PSMain(VSOutput input)
{
    float4 base = baseTexture.Sample(smp_base, input.texcoord);
    precise float4 color = base;
    if (kind == 0u)
    {
        color = float4(1.0f, 0.0f, 1.0f, 1.0f);
    }
    else if (kind == 2u)
    {
        float4 weights = maskTexture.Sample(smp_base, input.texcoord);
        precise float weight = weights.r + weights.g + weights.b + weights.a;
        precise float2 detailUv = input.texcoord * scale;
        float4 detailR = detailRTexture.Sample(smp_base, detailUv);
        float4 detailG = detailGTexture.Sample(smp_base, detailUv);
        float4 detailB = detailBTexture.Sample(smp_base, detailUv);
        float4 detailA = detailATexture.Sample(smp_base, detailUv);
        if (weight > 0.0f)
        {
            precise float4 detail = detailR * weights.r;
            detail += detailG * weights.g;
            detail += detailB * weights.b;
            detail += detailA * weights.a;
            precise float3 terrainColor = 2.0f * base.rgb * (detail.rgb / weight);
            color.rgb = terrainColor;
            color.a = base.a;
        }
    }
    else if (kind == 3u)
    {
        clip(base.a - alphaRef);
    }

    PSOutput output;
    output.id = visual + 1u;
    output.color = float4(color.rgb, 1.0f);
    return output;
}
)";

struct alignas(16) Constants
{
    float viewProjection[16];
    std::uint32_t visual;
    std::uint32_t material;
    std::uint32_t kind;
    float scale;
    float alphaRef;
    float pad[3];
};

static_assert(sizeof(Constants) == 96);
static_assert(offsetof(Constants, viewProjection) == 0);
static_assert(offsetof(Constants, alphaRef) == 80);

} // namespace level_surface
