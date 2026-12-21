#pragma once

// level_exposure_shader.h — native per-frame exposure reduction shader
// (N8 M1 fix F2, input parity in round 5). One constexpr HLSL source only.
//
// Fullscreen pass (SV_VertexID, no input layout) that reduces the
// deferred FP16 Scene plane (t0) to a 64x64 grid carrying R4's
// luminance-chain input values, not raw linear luminance. Per pixel
// it reproduces the GA chain measured from the ex74 reference:
//   generic0 sample g = pow(linear, 1/2.2)        (LinearTosRGB)
//   tonemap_high: pow(g^2.2 * prevScale, 1/2.2) / def_hdr (9)
//               = pow(linear * prevScale, 1/2.2) / 9
//   bloom_build average: ((s0+s1)+(s2+s3)) / 2  = 2 * mean(s)
//   $user$bloom1 is R8G8B8A8_UNORM: quantize to 8 bits
//   bloom_luminance_1: dot(q, LUMINANCE_VECTOR * def_hdr)
// The CPU averages the grid (the 64->8->1 stages are plain means of
// means) giving `result` before bloom_luminance_3's pow(result, 2.2),
// which level_exposure::targetScale applies. prevScale is the last
// folded adapted scale at record time (R4 uses the previous pool
// value; the native readback ring makes this a few frames older in
// transients, identical at steady state).
//
// b0 root constants (8 words): uint width, uint height,
// float prevScale, float pad x5.
// Author: Muse Wonder (T3 Code)

namespace level_exposure_shader
{

inline constexpr char source[] = R"(
cbuffer ExposureConstants : register(b0)
{
    uint width;
    uint height;
    float prevScale;
    float pad1;
    float pad2;
    float pad3;
    float pad4;
    float pad5;
};

Texture2D<float4> t_scene : register(t0);

struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    VSOutput output;
    float x = vertexId == 1u ? 3.0f : -1.0f;
    float y = vertexId == 2u ? 3.0f : -1.0f;
    output.position = float4(x, y, 0.0f, 1.0f);
    return output;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    int2 cell = int2(input.position.xy);
    int x0 = cell.x * (int)width / 64;
    int x1 = max(x0 + 1, (cell.x + 1) * (int)width / 64);
    int y0 = cell.y * (int)height / 64;
    int y1 = max(y0 + 1, (cell.y + 1) * (int)height / 64);
    float sum = 0.0f;
    int count = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            float3 c = t_scene.Load(int3(x, y, 0)).rgb;
            float3 b = pow(max(c * prevScale, 0.0f), 0.45454545f) * (2.0f / 9.0f);
            float3 q = floor(saturate(b) * 255.0f + 0.5f) / 255.0f;
            sum += dot(q, float3(0.2125f, 0.7154f, 0.0721f)) * 9.0f;
            ++count;
        }
    float lum = count > 0 ? sum / (float)count : 0.0f;
    return float4(lum, lum, lum, 1.0f);
}
)";

} // namespace level_exposure_shader
