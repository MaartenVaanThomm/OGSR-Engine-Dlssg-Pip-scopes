// ABI 14 "Scene encoding": R4 keeps the scene gamma encoded from combine_1 to
// the tone map (common_functions.h:32 decodes it there). Alpha is kept.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
Texture2D<float4> source : register(t0);

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    return float4(id == 1 ? 3.0f : -1.0f, id == 2 ? 3.0f : -1.0f, 0.0f, 1.0f);
}

float4 PSMain(float4 position : SV_Position) : SV_Target0
{
    float4 colour = source.Load(int3(position.xy, 0));
    return float4(pow(max(colour.rgb, 0.0f), 1.0f / 2.2f), colour.a);
}
