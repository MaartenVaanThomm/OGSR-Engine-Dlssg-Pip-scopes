#pragma once

// N7 M1 (C): shared deferred-only animated model shading (native D3D12).
// Standalone: C++ standard headers only, no engine or graphics includes.
// The HLSL text below is the single shared model fragment both the rigid
// and skin deferred variants prepend AFTER level_gbuffer::source and BEFORE
// their own deferredSource (Worker K concatenates the three and compiles
// VSDeferred/PSDeferred, shader model 5.0, strictness + O3). It provides the
// b2 LevelModelConstants cbuffer (exactly 16 inline root DWORDs / 64 bytes,
// visible VS+PS), the six pixel-only model textures t0..t5 plus the s0
// sampler, and small helpers both variants call. It declares no entry points
// and redefines none of the sibling helpers (orderedDot3, normalizedNormal),
// so concatenation never collides. Every helper here is model-prefixed.
//
// b2 layout (K fills from level_model_surface::Binding in this exact order):
// modelMode, modelMaterial, modelScale, modelParallax, modelPositive,
// modelNegative, modelTranslation. XYZ of modelPositive/modelNegative carry
// the hemi data, XYZ of modelTranslation carries deferredView[12..14]
// (zero on hands). The w lanes carry alphaRef, foliage gloss and wetness.
// Interactive foliage shading by GPT-6.3 Astra (Codex).
//
// Author: Muse Spark 1.3 (T3 Code).

#include <cstddef>
#include <cstdint>

namespace level_model_shader
{

inline constexpr char source[] = R"(
cbuffer LevelModelConstants : register(b2)
{
    uint modelMode;
    float modelMaterial;
    float modelScale;
    float modelParallax;
    float4 modelPositive;
    float4 modelNegative;
    float4 modelTranslation;
};

Texture2D<float4> modelTex0 : register(t0);
Texture2D<float4> modelTex1 : register(t1);
Texture2D<float4> modelTex2 : register(t2);
Texture2D<float4> modelTex3 : register(t3);
Texture2D<float4> modelTex4 : register(t4);
Texture2D<float4> modelTex5 : register(t5);
SamplerState modelSampler : register(s0);

// Per-vertex hemisphere from the UNNORMALIZED world normal: per component,
// pick the positive hemi datum when the component is >= 0, else the
// negative one, then project the absolute normal onto the pick.
float ModelHemi(float3 worldNormal, float3 positiveXyz, float3 negativeXyz)
{
    float3 pick = float3(
        worldNormal.x < 0.0f ? negativeXyz.x : positiveXyz.x,
        worldNormal.y < 0.0f ? negativeXyz.y : positiveXyz.y,
        worldNormal.z < 0.0f ? negativeXyz.z : positiveXyz.z);
    return saturate(dot(abs(worldNormal), pick));
}

// Safe normalize with a (0,0,1) fallback for degenerate input.
float3 ModelSafeNormal(float3 v)
{
    float lenSq = dot(v, v);
    float3 result = float3(0.0f, 0.0f, 1.0f);
    [branch] if (lenSq > 0.000000000001f)
    {
        result = v * rsqrt(lenSq);
    }
    return result;
}

// Tangent-space parallax eye from -viewPos through the (view-space) basis.
// Degenerate eye normalizes to zero xy.
float2 ModelParallaxEye(float3 viewPos, float3 tangentView, float3 binormalView, float3 normalView)
{
    float2 result = float2(0.0f, 0.0f);
    float3 eye = float3(
        dot(-viewPos, tangentView),
        dot(-viewPos, binormalView),
        dot(-viewPos, normalView));
    float lenSq = dot(eye, eye);
    [branch] if (lenSq > 0.000000000001f)
    {
        result = (eye * rsqrt(lenSq)).xy;
    }
    return result;
}

// Detail bump blend: base tangent normal plus the detail deviation, with the
// correction applied to red/green and multiplicatively to blue.
float3 ModelDetailNormal(float3 base, float4 detailNormal, float4 correction)
{
    float3 result = float3(0.0f, 0.0f, 1.0f);
    float3 d = (2.0f * detailNormal.abg - 1.0f) + (2.0f * correction.rgb - 1.0f);
    float3 blended = float3(base.xy + d.xy, base.z * d.z);
    float lenSq = dot(blended, blended);
    [branch] if (lenSq > 0.000000000001f)
    {
        result = blended * rsqrt(lenSq);
    }
    return result;
}

struct ModelPsResult
{
    float4 albedoGloss;
    float4 positionData;
};

// Shared dry-calibration pixel body for the rigid and skin deferred
// variants (both PSDeferred entries forward to this). Takes only plain
// interpolant values, so it compiles before either variant declares its
// VSOutput; PackPosition comes from level_gbuffer::source (concatenated
// first), per-draw data from the b2 block above. A degenerate tangent
// basis (dot(T,T) or dot(B,B) at/near zero, e.g. sanitized T=B=0 with a
// negative bump z that would flip the mesh normal) falls back to the
// normalized mesh normal everywhere, including a zero parallax eye.
ModelPsResult ModelShadePixel(
    float2 uv,
    float hemi,
    float viewDepth,
    float3 viewPos,
    float3 viewTangent,
    float3 viewBinormal,
    float3 viewNormal,
    float3x3 modelWorld,
    float4 cameraRotation[3])
{
    ModelPsResult result;
    [branch] if (modelMode == 11u)
    {
        // R4 deffer_base_aref_bump-hq uses the object axes, not a tangent
        // basis. It has no parallax and its virtual height is zero.
        float4 base = modelTex0.Sample(modelSampler, uv);
        float2 xy = modelTex1.Sample(modelSampler, uv).ab * 2.0f - 1.0f;
        clip(base.a - modelPositive.w);
        xy = (xy + 0.02f) * max(5.0f * modelTranslation.w, 3.0f);
        float3 n = mul(float3(xy.x, 1.0f, xy.y), modelWorld);
        float3 vn = ModelSafeNormal(float3(dot(n, cameraRotation[0].xyz),
            dot(n, cameraRotation[1].xyz), dot(n, cameraRotation[2].xyz)));
        result.albedoGloss = float4(base.rgb, modelNegative.w);
        result.positionData = PackPosition(vn, viewDepth, hemi, modelMaterial);
        return result;
    }
    float2 baseUv = uv;
    float2 finalUv = baseUv;
    float height = 0.0f;
    bool hasBasis = dot(viewTangent, viewTangent) > 0.000000000001f
        && dot(viewBinormal, viewBinormal) > 0.000000000001f;
    [branch] if (modelMode == 4u || modelMode == 5u || modelMode == 12u)
    {
        // Classic parallax only: height from t2 alpha at the ORIGINAL uv,
        // tangent-space eye from -viewPos, safely normalized; zero when
        // the basis is degenerate.
        height = modelTex2.Sample(modelSampler, baseUv).a;
        float2 eyeXy = float2(0.0f, 0.0f);
        [branch] if (hasBasis)
        {
            eyeXy = ModelParallaxEye(viewPos, viewTangent, viewBinormal, viewNormal);
        }
        finalUv = baseUv + (height - 0.5f) * modelParallax * eyeXy;
    }
    float3 albedo;
    float gloss;
    float3 viewN;
    float depth;
    [branch] if (modelMode == 1u || modelMode == 2u || modelMode == 10u || modelMode == 13u || modelMode == 15u)
    {
        // Flat/Aref: raw t0 albedo, normalized mesh normal, pinned gloss.
        // Aref (mode 2) clips against modelPositive.w (binding.alphaRef);
        // Flat (mode 1) never clips. Single t0 sample, no A2C.
        float4 flatSample = modelTex0.Sample(modelSampler, finalUv);
        [branch] if (modelMode == 2u)
        {
            clip(flatSample.a - modelPositive.w);
        }
        albedo = flatSample.rgb;
        [branch] if (modelMode == 10u)
            albedo *= 2.0f * modelTex1.Sample(modelSampler, finalUv * modelScale).rgb;
        // R4 models_compscreen.ps: modelScale = timers.z, modelParallax = affects^2 * 30.
        [branch] if (modelMode == 15u)
            albedo += frac(sin(dot(uv * modelScale, float2(12.9898f, 78.233f))) * 43758.5453f) * 0.5f
                * modelParallax + 0.1f;
        viewN = ModelSafeNormal(viewNormal);
        // R4 deffer_base_hud_flat.ps: gloss comes from rain drops only.
        gloss = modelMode == 13u ? 0.0f : 2.0f / 255.0f;
        depth = viewDepth + viewN.z * 0.025f;
    }
    else
    {
        float4 bump = modelTex1.Sample(modelSampler, finalUv);
        float3 tangentN = 2.0f * bump.abg - 1.0f;
        gloss = bump.r;
        [branch] if (modelMode == 8u || modelMode == 9u || modelMode == 14u)
        {
            // Hud/HudPN dry calibration: rain drops omitted, +1 on z.
            tangentN.z += 1.0f;
        }
        [branch] if (modelMode == 5u || modelMode == 7u)
        {
            // DetailClassic (5): color t3, detail normal t4, correction t5.
            // DetailPN (7): color t2, detail normal t3, correction t4.
            float2 detailUv = finalUv * modelScale;
            float4 colorMap;
            float4 detailN;
            float4 correct;
            [branch] if (modelMode == 5u)
            {
                colorMap = modelTex3.Sample(modelSampler, detailUv);
                detailN = modelTex4.Sample(modelSampler, detailUv);
                correct = modelTex5.Sample(modelSampler, detailUv);
            }
            else
            {
                colorMap = modelTex2.Sample(modelSampler, detailUv);
                detailN = modelTex3.Sample(modelSampler, detailUv);
                correct = modelTex4.Sample(modelSampler, detailUv);
            }
            albedo = modelTex0.Sample(modelSampler, finalUv).rgb * 2.0f * colorMap.rgb;
            gloss = gloss * 2.0f * detailN.r;
            tangentN = ModelDetailNormal(tangentN, detailN, correct);
        }
        else
        {
            float4 baseSample = modelTex0.Sample(modelSampler, finalUv);
            [branch] if (modelMode == 14u)
            {
                clip(baseSample.a - modelPositive.w);
            }
            albedo = baseSample.rgb;
            // OGSR USE_TDETAIL without USE_TDETAIL_BUMP (GPT-6.3 Astra, Codex).
            [branch] if (modelMode == 12u)
            {
                float4 detail = modelTex3.Sample(modelSampler, finalUv * modelScale);
                albedo *= detail.rgb * 2.0f;
                gloss *= detail.a * 2.0f;
            }
        }
        viewN = ModelSafeNormal(viewNormal);
        [branch] if (hasBasis)
        {
            float3 mapped = viewTangent * tangentN.x
                + viewBinormal * tangentN.y
                + viewNormal * tangentN.z;
            [branch] if (dot(mapped, mapped) > 0.000000000001f)
            {
                viewN = mapped * rsqrt(dot(mapped, mapped));
            }
        }
        depth = viewDepth + viewN.z * height * 0.05f;
    }
    result.albedoGloss = float4(albedo, gloss);
    result.positionData = PackPosition(viewN, depth, hemi, modelMaterial);
    return result;
}
)";

} // namespace level_model_shader
