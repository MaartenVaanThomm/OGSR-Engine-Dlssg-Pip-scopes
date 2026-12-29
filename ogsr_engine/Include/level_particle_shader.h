#pragma once

// N7 M4 native particle shader.
// Author - DeepSeek V4.1 Flash (OpenCode, T3 Code).

#include <cstdint>

namespace level_particle_shader
{

struct Constants
{
    float viewProjection[16];
    float fogPlane[4];
};
static_assert(sizeof(Constants) == 80,
    "particle constants must contain twenty 32-bit words");

inline constexpr char source[] = R"(
cbuffer ParticleConstants : register(b0)
{
    row_major float4x4 viewProjection;
    float4 fogPlane;
};

Texture2D<float4> sprite : register(t0);
Texture2D<float4> positionData : register(t1);
SamplerState spriteSampler : register(s0);
SamplerState distortionSampler : register(s1);

struct VSInput
{
    float3 position : POSITION0;
    float4 color : COLOR0;
    float2 texcoord : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_Position;
    float4 color : COLOR0;
    float2 texcoord : TEXCOORD0;
    float fog : TEXCOORD1;
    float clipZ : TEXCOORD2;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    float4 world = float4(input.position, 1.0f);
    float4 clip = mul(world, viewProjection);
    output.position = clip;
    output.color = input.color.bgra;
    output.texcoord = input.texcoord;
    output.fog = saturate(dot(world, fogPlane));
    output.clipZ = clip.z;
    return output;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    float4 color = sprite.Sample(spriteSampler, input.texcoord) * input.color;
    int3 pixel = int3(int2(input.position.xy), 0);
    float spaceDepth = positionData.Load(pixel).z - input.clipZ - 0.1f;
    if (spaceDepth < -0.2f)
        spaceDepth = 100000.0f;
    float f = saturate(spaceDepth * 1.3f);
    float contrast = (f <= 0.5f)
        ? (2.0f * f * f)
        : (1.0f - 2.0f * (1.0f - f) * (1.0f - f));
    color *= contrast;
    clip(color.a - 0.01f / 255.0f);
    color.a *= input.fog * input.fog;
    return color;
}

// R4 blends particles and the fixed-function transparent meshes over a
// gamma-encoded target. The FP16 Scene plane is linear, so it is encoded
// before those draws and decoded after them.
float4 VSFull(uint id : SV_VertexID) : SV_Position
{
    return float4((id == 1) ? 3.0f : -1.0f, (id == 2) ? 3.0f : -1.0f,
        0.0f, 1.0f);
}

float4 PSEncode(float4 position : SV_Position) : SV_Target0
{
    float4 color = sprite.Load(int3(int2(position.xy), 0));
    return float4(pow(max(color.rgb, 0.0f), 1.0f / 2.2f), color.a);
}

// positionData holds the linear Scene from before the encode here. A pixel
// that nothing drew over keeps those exact values: pow() there and back is
// not lossless in FP16.
float4 PSDecode(float4 position : SV_Position) : SV_Target0
{
    int3 pixel = int3(int2(position.xy), 0);
    float4 color = sprite.Load(pixel);
    float4 linearScene = positionData.Load(pixel);
    float3 untouched = pow(max(linearScene.rgb, 0.0f), 1.0f / 2.2f);
    if (all(abs(color.rgb - untouched) <= untouched * 0.002f + 0.000001f))
        return linearScene;
    return float4(pow(max(color.rgb, 0.0f), 2.2f), color.a);
}

float4 PSDistort(VSOutput input) : SV_Target0
{
    float4 sampled = sprite.Sample(distortionSampler, input.texcoord);
    float average = dot(input.color.rgb, float3(0.33f, 0.33f, 0.33f));
    return float4(sampled.rgb,
        sampled.a * average * input.fog * input.fog);
}

void PSHeat(VSOutput input, out float4 scene : SV_Target0, out float4 heat : SV_Target1)
{
    scene = PSMain(input);
    heat = scene.a > 0.2f ? float4(0, (scene.r + scene.g + scene.b) / 3.0f, 0, 1) : 0;
}
)";

} // namespace level_particle_shader
