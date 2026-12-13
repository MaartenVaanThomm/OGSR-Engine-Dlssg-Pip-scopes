#pragma once

namespace level_diag
{

inline constexpr char source[] = R"(
cbuffer LevelConstants : register(b0)
{
    row_major float4x4 vp;
    uint visual;
    uint material;
    uint pad0;
    uint pad1;
};

struct VSInput
{
    float3 position : POSITION0;
};

struct VSOutput
{
    float4 position : SV_Position;
    nointerpolation uint visual : TEXCOORD0;
    nointerpolation uint material : TEXCOORD1;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    output.position = mul(float4(input.position, 1.0f), vp);
    output.visual = visual;
    output.material = material;
    return output;
}

struct PSOutput
{
    uint id : SV_Target0;
    float4 color : SV_Target1;
};

PSOutput PSMain(VSOutput input)
{
    PSOutput output;
    output.id = input.visual + 1;
    output.color = float4(
        (input.material & 255u),
        ((input.material >> 8u) & 255u),
        ((input.material >> 16u) & 255u),
        255u) / 255.0f;
    return output;
}
)";

} // namespace level_diag
