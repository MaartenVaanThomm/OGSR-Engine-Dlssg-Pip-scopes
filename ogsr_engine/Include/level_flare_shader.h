#pragma once
// HLSL of the DX12 sun gradient flare pass, copied verbatim from
// ogsr_engine/Layers/xrRenderDX10/r5_native_flare.h at d1c6ee9f0 so that Vulkan
// can compile it without the D3D12 recorder.
// Shader author: Claude Sonnet 5.6.
// Extraction: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

namespace level_flare_shader
{
inline constexpr char source[] = R"(
cbuffer C : register(b0) { row_major float4x4 vp; float4 corners[4]; float4 color; };
Texture2D gradient : register(t0);
Texture2D position : register(t1);
SamplerState linearWrap : register(s0);
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
V VSMain(uint id : SV_VertexID)
{
    V o;
    o.pos = mul(corners[id], vp);
    o.uv = float2(id >> 1, id & 1);
    return o;
}
float4 PSMain(V i) : SV_Target
{
    float depth = position.Load(int3(i.pos.xy, 0)).z;
    if (depth < 0.01f)
        depth = 100000.0f;
    clip(depth - 1.7f);
    return gradient.Sample(linearWrap, i.uv) * color;
}
// The sun disc in the sky (effects_sun). R4 clips it against the previous
// frame's position buffer (HUD pixels under 1.7 m); this entry does not.
float4 PSDisc(V i) : SV_Target
{
    return gradient.Sample(linearWrap, i.uv) * color;
}
)";
} // namespace level_flare_shader
