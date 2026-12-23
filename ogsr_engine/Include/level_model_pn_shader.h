#pragma once

// N7 M1 (C): deferred-only animated-model PN-triangle tessellation (native D3D12).
// Standalone: C++ standard headers only, no engine or graphics includes.
// The HLSL text below is the single shared hull/domain pair for the rigid
// and skin deferred variants. It is appended AFTER the existing
// concatenation level_gbuffer::source + level_model_shader::source +
// level_rigid::deferredSource OR level_skin::deferredSource (Worker K
// compiles entries HSModel with hs_5_0 and DSModel with ds_5_0, strictness
// + O3); it is never compiled on its own. It declares the two HSModel and
// DSModel entry points and redefines none of the sibling helpers or
// structs, so concatenation never collides. The hull stage reuses the variant VSOutput as its per-control
// point input and output; the domain stage returns the same VSOutput for
// the shared PSDeferred pixel body. Only PN displacement applies: no height
// displacement, no jitter, and the domain normal/tangent/binormal/hemi/uv
// stay linear even for interior samples (the patch normal is never
// recomputed into the outputs).
//
// b3 layout (Worker K fills all 20 DWORDs, visible to HS+DS, 80 bytes
// total): pnProjection (row-major 4x4 at byte 0), pnFactor (float at byte
// 64), pnPad (float3 zero padding at byte 68).
//
// View-space PN math follows the live R4 hull/domain pass: triangle domain
// with pow2 partitioning and counter-clockwise output, one tess factor from
// pnFactor on all three edges and the inside, guarded corner normals, the
// cubic edge/center cage plus quadratic edge normals, the back-face cull
// over the six corner/edge normal depths plus corner depths, the near-edge
// barycentric warp, counter-clockwise corner weights (z for input 0, y for
// input 1, x for input 2), the exact-boundary linear-position rule, and the
// pnProjection clip with viewDepth from clip w. Degenerate or non-finite
// normals keep a finite cage: normalization and edge solves fall back
// instead of dividing by zero, and the cull only fires when the corner
// normals, edge spans and summed normal pairs are all valid. Non-finite
// corner positions are not sanitized: they fail the cull gate but still
// flow into the pass-through interpolants and displacement.
//
// Author: Muse Spark 1.3 (T3 Code).

namespace level_model_pn
{

inline constexpr char source[] = R"(
cbuffer LevelModelPN : register(b3)
{
    row_major float4x4 pnProjection;
    float pnFactor;
    float3 pnPad;
};

// Cubic PN control cage of one view-space triangle. Corners are excluded:
// they stay the domain control points. Edge points pull each corner a
// third of the way toward its neighbour and project the span out of the
// corner normal plane; the center blends the six edge points away from the
// flat centroid. Edge normals are the quadratic normal controls.
struct PnPatchData
{
    float3 edgePos210 : POSITION3;
    float3 edgePos120 : POSITION4;
    float3 edgePos021 : POSITION5;
    float3 edgePos012 : POSITION6;
    float3 edgePos102 : POSITION7;
    float3 edgePos201 : POSITION8;
    float3 centerPos111 : CENTER;
    float3 edgeNrm110 : NORMAL3;
    float3 edgeNrm011 : NORMAL4;
    float3 edgeNrm101 : NORMAL5;
};

struct PnConstantData
{
    float edgeFactor[3] : SV_TessFactor;
    float innerFactor : SV_InsideTessFactor;
    PnPatchData cage;
};

// Finite, non-degenerate vector check: every lane finite and the squared
// length above the shared degenerate epsilon.
bool PnValidVector(float3 v)
{
    float lenSq = dot(v, v);
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z)
        && isfinite(lenSq) && (lenSq > 0.000000000001f);
}

// Guarded normalize: zero, non-finite or degenerate input yields +z, so a
// broken vertex normal can never poison the cage with NaN.
float3 PnSafeNormal(float3 v)
{
    float3 safe = float3(0.0f, 0.0f, 1.0f);
    [branch] if (PnValidVector(v))
    {
        safe = v * rsqrt(dot(v, v));
    }
    return safe;
}

// Quadratic normal control point on one edge: removes from the summed
// corner normals the part running along the edge, then normalizes. A
// collapsed or non-finite edge keeps the plain summed direction instead of
// dividing by zero.
float3 PnEdgeNormal(float3 cornerA, float3 cornerB, float3 normalA, float3 normalB)
{
    float3 span = cornerB - cornerA;
    float3 total = normalA + normalB;
    float3 result = PnSafeNormal(total);
    float spanSq = dot(span, span);
    float along = dot(span, total);
    [branch] if (isfinite(spanSq) && isfinite(along) && (spanSq > 0.000000000001f))
    {
        result = PnSafeNormal(total - ((2.0f * along / spanSq) * span));
    }
    return result;
}

// One cubic edge control point near cornerA toward cornerB: a third of the
// way across, with the span projected out of the cornerA normal plane.
float3 PnEdgePos(float3 cornerA, float3 cornerB, float3 normalA)
{
    float3 span = cornerB - cornerA;
    return (2.0f * cornerA + cornerB - dot(span, normalA) * normalA) / 3.0f;
}

// Cubic PN cage from view-space corners and guarded corner normals.
PnPatchData PnBuildCage(float3 corners[3], float3 normals[3])
{
    PnPatchData cage;
    cage.edgePos210 = PnEdgePos(corners[0], corners[1], normals[0]);
    cage.edgePos120 = PnEdgePos(corners[1], corners[0], normals[1]);
    cage.edgePos021 = PnEdgePos(corners[1], corners[2], normals[1]);
    cage.edgePos012 = PnEdgePos(corners[2], corners[1], normals[2]);
    cage.edgePos102 = PnEdgePos(corners[2], corners[0], normals[2]);
    cage.edgePos201 = PnEdgePos(corners[0], corners[2], normals[0]);
    float3 edgeAvg = (cage.edgePos210 + cage.edgePos120 + cage.edgePos021 + cage.edgePos012 + cage.edgePos102 + cage.edgePos201) / 6.0f;
    float3 flatAvg = (corners[0] + corners[1] + corners[2]) / 3.0f;
    cage.centerPos111 = edgeAvg + ((edgeAvg - flatAvg) / 2.0f);
    cage.edgeNrm110 = PnEdgeNormal(corners[0], corners[1], normals[0], normals[1]);
    cage.edgeNrm011 = PnEdgeNormal(corners[1], corners[2], normals[1], normals[2]);
    cage.edgeNrm101 = PnEdgeNormal(corners[2], corners[0], normals[2], normals[0]);
    return cage;
}

PnConstantData PnPatchConstants(InputPatch<VSOutput, 3> ip, uint patchId : SV_PrimitiveID)
{
    PnConstantData data;
    float3 corners[3] = { ip[0].viewPos, ip[1].viewPos, ip[2].viewPos };
    float3 normals[3] = { PnSafeNormal(ip[0].viewNormal), PnSafeNormal(ip[1].viewNormal), PnSafeNormal(ip[2].viewNormal) };
    data.cage = PnBuildCage(corners, normals);
    data.edgeFactor[0] = pnFactor;
    data.edgeFactor[1] = pnFactor;
    data.edgeFactor[2] = pnFactor;
    data.innerFactor = pnFactor;
    // Back-face cull over the six corner/edge normal depths plus the three
    // corner depths. Fires only on fully valid input: the corner normals,
    // the three edge spans and the three summed normal pairs must each be
    // finite and non-degenerate, so a collapsed edge or a fallback normal
    // can never cull the patch.
    bool valid = PnValidVector(ip[0].viewNormal) && PnValidVector(ip[1].viewNormal) && PnValidVector(ip[2].viewNormal)
        && PnValidVector(corners[1] - corners[0]) && PnValidVector(corners[2] - corners[1]) && PnValidVector(corners[0] - corners[2])
        && PnValidVector(normals[0] + normals[1]) && PnValidVector(normals[1] + normals[2]) && PnValidVector(normals[2] + normals[0])
        && isfinite(corners[0].z) && isfinite(corners[1].z) && isfinite(corners[2].z);
    [branch] if (valid)
    {
        bool facingAway = (normals[0].z > 0.1f) && (normals[1].z > 0.1f) && (normals[2].z > 0.1f)
            && (data.cage.edgeNrm110.z > 0.1f) && (data.cage.edgeNrm011.z > 0.1f) && (data.cage.edgeNrm101.z > 0.1f)
            && (corners[0].z > 5.0f) && (corners[1].z > 5.0f) && (corners[2].z > 5.0f);
        [branch] if (facingAway)
        {
            data.edgeFactor[0] = -1.0f;
            data.edgeFactor[1] = -1.0f;
            data.edgeFactor[2] = -1.0f;
            data.innerFactor = -1.0f;
        }
    }
    return data;
}

[domain("tri")]
[partitioning("pow2")]
[outputtopology("triangle_ccw")]
[outputcontrolpoints(3)]
[patchconstantfunc("PnPatchConstants")]
VSOutput HSModel(InputPatch<VSOutput, 3> ip, uint pointId : SV_OutputControlPointID, uint patchId : SV_PrimitiveID)
{
    VSOutput result;
    result.position = ip[pointId].position;
    result.viewNormal = ip[pointId].viewNormal;
    result.viewDepth = ip[pointId].viewDepth;
    result.uv = ip[pointId].uv;
    result.hemi = ip[pointId].hemi;
    result.viewPos = ip[pointId].viewPos;
    result.viewTangent = ip[pointId].viewTangent;
    result.viewBinormal = ip[pointId].viewBinormal;
#ifdef HUD_PN_VELOCITY
    result.curClip = ip[pointId].curClip;
    result.prevClip = ip[pointId].prevClip;
#endif
    return result;
}

[domain("tri")]
VSOutput DSModel(PnConstantData input, float3 bary : SV_DomainLocation, const OutputPatch<VSOutput, 3> tri)
{
    VSOutput result;
    // Near-edge warp: samples off the original edges but near the center
    // pull toward the edge so cracks never open between patches. The test
    // uses the original minimum: an exact-boundary sample keeps its linear
    // position below.
    float edgeMin = min(bary.x, min(bary.y, bary.z));
    [flatten] if (edgeMin != 0.0f)
    {
        [flatten] if (((1.0f / 3.0f) - edgeMin) > 0.01f)
        {
            float warpK = (1.0f / 3.0f) / ((1.0f / 3.0f) - edgeMin);
            warpK = edgeMin < 0.1f ? warpK : 1.0f;
            bary = lerp((1.0f / 3.0f).xxx, bary, warpK);
        }
    }

    // Corner weights follow the counter-clockwise domain order: the first
    // control point takes z, the second y, the third x.
    float w0 = bary.z;
    float w1 = bary.y;
    float w2 = bary.x;

    float3 linearPos = tri[0].viewPos * w0 + tri[1].viewPos * w1 + tri[2].viewPos * w2;

    float3 displaced =
        tri[0].viewPos * (w0 * w0 * w0) + tri[1].viewPos * (w1 * w1 * w1) + tri[2].viewPos * (w2 * w2 * w2)
        + input.cage.edgePos210 * (3.0f * w0 * w0 * w1)
        + input.cage.edgePos120 * (3.0f * w0 * w1 * w1)
        + input.cage.edgePos201 * (3.0f * w0 * w0 * w2)
        + input.cage.edgePos021 * (3.0f * w1 * w1 * w2)
        + input.cage.edgePos102 * (3.0f * w0 * w2 * w2)
        + input.cage.edgePos012 * (3.0f * w1 * w2 * w2)
        + input.cage.centerPos111 * (6.0f * w0 * w1 * w2);
    [flatten] if (edgeMin == 0.0f)
    {
        displaced = linearPos;
    }

    // Linear attributes even for interior samples: the patch normal is
    // never recomputed into the outputs.
    result.viewPos = displaced;
    result.viewNormal = tri[0].viewNormal * w0 + tri[1].viewNormal * w1 + tri[2].viewNormal * w2;
    result.viewTangent = tri[0].viewTangent * w0 + tri[1].viewTangent * w1 + tri[2].viewTangent * w2;
    result.viewBinormal = tri[0].viewBinormal * w0 + tri[1].viewBinormal * w1 + tri[2].viewBinormal * w2;
    result.hemi = tri[0].hemi * w0 + tri[1].hemi * w1 + tri[2].hemi * w2;
    result.uv = tri[0].uv * w0 + tri[1].uv * w1 + tri[2].uv * w2;
    float4 clip = mul(float4(displaced, 1.0f), pnProjection);
    result.position = clip;
    result.viewDepth = clip.w;
#ifdef HUD_PN_VELOCITY
    // R4 displaces raster position only. Motion clips follow the warped
    // barycentrics on the original control triangle.
    result.curClip = tri[0].curClip * w0 + tri[1].curClip * w1 + tri[2].curClip * w2;
    result.prevClip = tri[0].prevClip * w0 + tri[1].prevClip * w1 + tri[2].prevClip * w2;
#endif
    return result;
}
)";

} // namespace level_model_pn
