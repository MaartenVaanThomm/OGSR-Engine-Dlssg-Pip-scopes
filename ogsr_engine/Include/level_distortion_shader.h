#pragma once
// HLSL of the DX12 distortion combine pass, copied verbatim from
// ogsr_engine/Layers/xrRenderDX10/r5_native_distortion.h at d1c6ee9f0 so that Vulkan
// can compile it without the D3D12 recorder.
// Shader author: DeepSeek V4.1 Flash (OpenCode, T3 Code).
// Extraction: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

namespace level_distortion_shader
{
inline constexpr char source[] = R"(
cbuffer DistortionConstants : register(b0)
{
    uint2 dimensions;
    uint2 padding;
};

Texture2D<float4> distortionMask : register(t0);
Texture2D<float4> positionData : register(t1);
Texture2D<float4> sceneData : register(t2);
SamplerState pointClamp : register(s0);

struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    VSOutput output;
    float2 corner = float2((vertexId << 1) & 2u, vertexId & 2u);
    output.position = float4(
        corner.x * 2.0f - 1.0f, 1.0f - corner.y * 2.0f, 0.0f, 1.0f);
    return output;
}

float4 PSCombine(float4 position : SV_Position) : SV_Target0
{
    float2 dimensionsF = float2(dimensions.x, dimensions.y);
    float2 uv = position.xy / dimensionsF;
    float4 mask = distortionMask.SampleLevel(pointClamp, uv, 0);
    float2 offset = (mask.xy - (127.0f / 255.0f)) * 0.05f;
    float2 center = uv + offset;
    float depth = positionData.SampleLevel(pointClamp, uv, 0).z;
    float depthAtCenter = positionData.SampleLevel(pointClamp, center, 0).z;
    if (depthAtCenter < depth)
        center = uv;
    return sceneData.SampleLevel(pointClamp, center, 0);
}
)";
} // namespace level_distortion_shader
