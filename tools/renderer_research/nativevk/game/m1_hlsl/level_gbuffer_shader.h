#pragma once

// Reusable G-buffer packing math for the native D3D12 level path.
//
// Holds a standalone SM5 HLSL snippet (no entry points, no bindings) that
// later shaders prepend to their own source. The functions mirror the CPU
// packing semantics in tools/renderer_research/level_lighting/gbuffer.py:
// the position plane carries octahedral-encoded unit normals in xy, view
// depth in z, and the hemisphere/material bit word as a float in w.
//
// Assumptions: EncodeNormal inputs are finite with |x|+|y|+|z| > 0 (a zero,
// NaN or infinite normal is undefined); DecodeNormal/DecodeSurface inputs
// come from EncodeNormal/PackSurface output, so the unfolded vector is
// nonzero and the word carries the guard/sign bits described below.
// Magnitudes are ignored (only direction is encoded); no colour clamping is
// applied anywhere here.
//
// Author -- Muse Spark 1.3 (T3 Code harness).

namespace level_gbuffer
{

inline constexpr char source[] = R"(
// Octahedral encode of a view-space normal into [0,1]^2. Projects onto the
// octahedron by L1 length, then folds the -z hemisphere.
float2 EncodeNormal(float3 n)
{
    float invL1 = 1.0f / (abs(n.x) + abs(n.y) + abs(n.z));
    float x = n.x * invL1;
    float y = n.y * invL1;
    float z = n.z * invL1;
    if (z < 0.0f)
    {
        float ox = x;
        float oy = y;
        float sx = (ox >= 0.0f) ? 1.0f : -1.0f;
        float sy = (oy >= 0.0f) ? 1.0f : -1.0f;
        x = (1.0f - abs(oy)) * sx;
        y = (1.0f - abs(ox)) * sy;
    }
    return float2(x * 0.5f + 0.5f, y * 0.5f + 0.5f);
}

// Inverse of EncodeNormal: unfolds the -z fold, then normalizes.
float3 DecodeNormal(float2 xy)
{
    float2 f = xy * 2.0f - 1.0f;
    float az = 1.0f - abs(f.x) - abs(f.y);
    float t = clamp(-az, 0.0f, 1.0f);
    float nx = f.x + ((f.x >= 0.0f) ? -t : t);
    float ny = f.y + ((f.y >= 0.0f) ? -t : t);
    return normalize(float3(nx, ny, az));
}

// Packs an 8-bit hemisphere code and a 5-bit material code into the float
// word stored in the position plane w channel. Bit layout (matches the
// CPU reference): bit 30 set, bits 13..20 hemisphere, bits 21..25 material,
// bit 26 guard when material bit 4 (0x02000000) is clear, bit 31 sign guard
// duplicating material bit 4. The low 13 bits stay zero and the exponent is
// kept away from 0/31 so the half stored in RGBA16F widens back exactly.
float PackSurfaceCodes(uint hemi8, uint material5)
{
    uint packed = 0x40000000u | ((hemi8 & 255u) << 13) | ((material5 & 31u) << 21);
    if ((packed & 0x02000000u) == 0u)
    {
        packed |= 0x04000000u;
    }
    if ((material5 & 16u) != 0u)
    {
        packed |= 0x80000000u;
    }
    return asfloat(packed);
}

// Float front end: hemisphere in [0,1] saturates, then scales by 255.9 and
// truncates; material is divided by 1.333333333, scaled by 31, truncated,
// and reduced mod 32. Each float bin maps onto exactly one code.
float PackSurface(float hemi, float material)
{
    uint hc = (uint)trunc(saturate(hemi) * 255.9f);
    int m = (int)trunc((material / 1.333333333f) * 31.0f);
    return PackSurfaceCodes(hc, (((uint)m) & 31u));
}

// Decodes the packed word: x is hemisphere code / 254.8 (values slightly
// above 1 are valid), y is material code * (1/31) * 1.333333333 in [0,4/3).
float2 DecodeSurface(float word)
{
    uint bits = asuint(word);
    uint hc = (bits >> 13) & 255u;
    uint mc = ((bits >> 21) & 15u) + ((bits >> 27) & 16u);
    return float2((float)hc / 254.8f, (float)mc * (1.0f / 31.0f) * 1.333333333f);
}

// Full position-plane pixel: xy oct normal, z view depth, w packed word.
float4 PackPosition(float3 normal, float depth, float hemi, float material)
{
    return float4(EncodeNormal(normal), depth, PackSurface(hemi, material));
}
)";

} // namespace level_gbuffer
