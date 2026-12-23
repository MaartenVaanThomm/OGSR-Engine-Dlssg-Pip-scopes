#pragma once

// N7 M4 native priority-one Vertex forward pass shader.
// Independently implemented from the measured R4 vert/vert math; no original
// shader text is copied.
// Author - DeepSeek V4.1 Flash (OpenCode Go).

#include <cstdint>

namespace level_forward_shader
{

struct Constants
{
    float viewProjection[16];
    float ambient[4];
    float hemi[4];
    float sunDirection[4];
    float sunColor[4];
    float fogPlane[4];
    float fogColor[4];
    float flags[4];
};
static_assert(sizeof(Constants) == 176,
    "forward constants must contain forty-four 32-bit words");
static_assert(sizeof(Constants) / sizeof(std::uint32_t) == 44,
    "forward root constants must fit in sixty 32-bit words");

inline constexpr char source[] = R"(
cbuffer ForwardConstants : register(b0)
{
    row_major float4x4 viewProjection;
    float4 ambient;
    float4 hemi;
    float4 sunDirection;
    float4 sunColor;
    float4 fogPlane;
    float4 fogColor;
    float4 flags;
};

Texture2D<float4> baseTexture : register(t0);
SamplerState levelSampler : register(s0);

struct VSInput
{
    float3 position : POSITION0;
    float4 normal : NORMAL0;
    float4 tangent : TANGENT0;
    float4 binormal : BINORMAL0;
    float4 color : COLOR0;
    int2 texcoord : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_Position;
    float2 texcoord : TEXCOORD0;
    float3 lighting : COLOR0;
    float fog : TEXCOORD1;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    float4 world = float4(input.position, 1.0f);
    output.position = mul(world, viewProjection);

    float3 N = 2.0f * input.normal.xyz - 1.0f;
    float3 lighting = input.color.zyx
        + hemi.xyz * (0.5f + 0.5f * N.y) * input.normal.w
        + sunColor.xyz * dot(N, -sunDirection.xyz) * input.color.w
        + ambient.xyz;
    output.lighting = lighting;
    output.texcoord = (float2(input.texcoord) +
        float2(input.tangent.w, input.binormal.w)) / 1024.0f;

    float fog = saturate(dot(world, fogPlane));
    if (flags.x != 0.0f)
    {
        float v = 1.0f - fog;
        float h = saturate((8.0f - world.y) / 16.0f);
        fog = 1.0f - saturate(
            v + h * h * (3.0f - 2.0f * h) * (v * 1.3f));
    }
    output.fog = fog;
    return output;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    float4 base = baseTexture.Sample(levelSampler, input.texcoord);
    float3 color = lerp(fogColor.rgb,
        base.rgb * input.lighting * 2.0f, input.fog);
    return float4(color, base.a * input.fog * input.fog);
}

// OGSR static light planes (GPT-6.3 Astra, Codex). Transform both
// directions in world space, where the view rotation cancels in the dot.
VSOutput VSPlane(VSInput input)
{
    VSOutput o = (VSOutput)0;
    o.position = mul(float4(input.position, 1), viewProjection);
    o.texcoord = (float2(input.texcoord) + float2(input.tangent.w, input.binormal.w)) / 1024.0f;
    float3 ray = input.position - flags.yzw;
    float3 n = 2.0f * input.normal.xyz - 1.0f;
    o.fog = abs(dot(ray, n)) * rsqrt(max(dot(ray, ray) * dot(n, n), 1e-20f));
    return o;
}

float4 PSPlane(VSOutput input) : SV_Target0
{
    float4 color = baseTexture.Sample(levelSampler, input.texcoord);
    return float4(color.rgb, color.a * input.fog);
}

// The selflight pass has no texture inputs and uses ZERO/ONE blending.
float4 VSPreserve(float3 position : POSITION0) : SV_Position
{
    return mul(float4(position, 1), viewProjection);
}

float4 PSPreserve() : SV_Target0
{
    return 0.0f;
}
)";

} // namespace level_forward_shader
