// Semantic frustum-cull compute shader (Shader Model 5.0) for Phase 4 static
// visibility research.
//
// Input contract: candidate leaves come only from geometry.bin as described in
// tools/renderer_research/overlap/CANDIDATES.md and docs/renderer/decisions/
// 0017-visibility.md. The host uploads the two current cameras (PiP and main)
// and one tightly packed row per leaf (uint32 ID followed by six binary32
// bounds in min-XYZ then max-XYZ order). No submitted-slot or expected-mask
// bits are uploaded; the GPU generates every output ID and both mask bits.
//
// Math contract (mirrors tools/renderer_research/overlap/frustum.py): the
// matrices are row-major X-Ray row-vector matrices (v' = v * M, translation
// in elements 12-14), so vertices use mul(mul(float4(corner, 1), view),
// proj). All eight box corners run through view then projection in binary32
// into homogeneous D3D clip space (-w <= x <= w, -w <= y <= w, 0 <= z <= w).
// The six signed inside distances are (x + w, w - x, y + w, w - y, z, w -
// z). A box is visible in a view unless one plane rejects all eight corners
// beyond the conservative tolerance: the per-plane maximum must reach
// -0.0001 absolute clip units. This test can keep boxes outside a frustum
// edge; it never evaluates portals, occlusion, LOD, lens scissor, or shadow
// visibility.
//
// Output contract: RWStructuredBuffer entry i holds the input ID plus the
// PiP and main bits (0 or 1) for input leaf i. The host pre-fills every
// entry with a 0xFFFFFFFF sentinel and rejects any entry the GPU did not
// overwrite, so a dead or short dispatch fails loudly instead of silently
// reporting invisible.

cbuffer Camera : register(b0)
{
    row_major float4x4 gPipView;    // PiP view, row-major, translation in _41.._43.
    row_major float4x4 gPipProj;    // PiP projection, row-major.
    row_major float4x4 gMainView;   // Main view, row-major.
    row_major float4x4 gMainProj;   // Main projection, row-major.
    uint gCount;                    // Leaf count; tail threads contribute zero.
    uint3 gPad;                     // Keeps the constant buffer a multiple of 16 bytes.
};

struct LeafInput
{
    uint id;        // Opaque per-frame leaf ID; echoed to the output.
    float3 boxMin;  // World-space bounds minimum (x, y, z).
    float3 boxMax;  // World-space bounds maximum (x, y, z).
};

struct MaskOutput
{
    uint id;    // Echo of the input ID; proves the GPU wrote this entry.
    uint pip;   // 1 when the box may intersect the PiP frustum, else 0.
    uint main;  // 1 when the box may intersect the main frustum, else 0.
};

StructuredBuffer<LeafInput> gLeaves : register(t0);
RWStructuredBuffer<MaskOutput> gMasks : register(u0);

// Conservative tolerance in absolute homogeneous clip units. Matches
// frustum.TOLERANCE in tools/renderer_research/overlap/frustum.py. Do not
// tune this after observing GPU output (decision 0017).
static const float kTolerance = 0.0001f;

// True when the world-space box may intersect the frustum described by the
// row-major view/projection pair.
bool BoxVisible(float3 boxMin, float3 boxMax,
                row_major float4x4 view, row_major float4x4 proj)
{
    // Per-plane maximum signed inside distance across the eight corners.
#ifdef VISVK_DOUBLE
    double best[6];
#else
    float best[6];
#endif
    for (uint init = 0; init < 6; ++init)
        best[init] = -3.402823466e+38f;

    for (uint corner = 0; corner < 8; ++corner)
    {
        float3 p = float3((corner & 1) ? boxMax.x : boxMin.x,
                          (corner & 2) ? boxMax.y : boxMin.y,
                          (corner & 4) ? boxMax.z : boxMin.z);
#ifdef VISVK_DOUBLE
        // Subdivided bounds can straddle the far-plane threshold in binary32.
        precise double4 v = mul(mul(double4(p, 1.0), (double4x4)view), (double4x4)proj);
        double dist[6];
#else
        float4 v = mul(mul(float4(p, 1.0f), view), proj);
        float dist[6];
#endif
        dist[0] = v.x + v.w;
        dist[1] = v.w - v.x;
        dist[2] = v.y + v.w;
        dist[3] = v.w - v.y;
        dist[4] = v.z;
        dist[5] = v.w - v.z;
        for (uint plane = 0; plane < 6; ++plane)
            best[plane] = max(best[plane], dist[plane]);
    }

    for (uint plane = 0; plane < 6; ++plane)
    {
        if (best[plane] < -kTolerance)
            return false;
    }
    return true;
}

#include "bins.hlsli"

[numthreads(64, 1, 1)]
void CSMain(uint3 dispatchId : SV_DispatchThreadID)
{
    uint i = dispatchId.x;
    MaskOutput result = (MaskOutput)0;
    if (i < gCount)
    {
        LeafInput leaf = gLeaves[i];
        result.id = leaf.id;
        result.pip = BoxVisible(leaf.boxMin, leaf.boxMax, gPipView, gPipProj) ? 1u : 0u;
        result.main = BoxVisible(leaf.boxMin, leaf.boxMax, gMainView, gMainProj) ? 1u : 0u;
        gMasks[i] = result;
    }
    writeBins(i / 64, i % 64, result.id, uint2(result.pip, result.main));
}
