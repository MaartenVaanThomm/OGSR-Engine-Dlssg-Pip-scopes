#version 450
// Static surface fragment stage: exact mirror of PSMain in
// ogsr_engine/Include/level_surface_shader.h at 459263f0c. The default build
// is the unlit lit == 0 path and compiles to the byte-identical SPIR-V of
// the accepted N4.2 header; -DLIT=1 adds the exact lit != 0 lighting block
// of the same PSMain (no tree or sky here, VSSky/PSSky live in sky.vert and
// sky.frag). Kind follows level_surface.h: Diagnostic 0 is solid magenta
// and never lit, Base 1 passes the albedo through, Terrain 2 blends the
// mask weights over the four detail channels with the DX12 ordered math
// (r+g+b+a weight, R G B A accumulation, 2 * base * detail / weight), Cutout
// 3 alpha-tests base.a against alphaRef like clip(). Set 0 bindings 0..5 are
// combined image samplers in Binding.images order: base, mask, detail R, G,
// B, A. Outputs: location 0 geometry id visual+1, location 1 the rendered
// color vec4(color.rgb, 1.0) that the N4.2 color attachment consumes (not
// the N3 packed material word, which stays world.frag-only), location 2 the
// identical rendered display color with alpha 1 instead of the N3
// display-only hash. Under -DLIT=1 the fragment also takes VSOutput.normal
// at location 1 and VSOutput.viewDepth (clip W) at location 2 and reads the
// 80-byte level_view::Atmosphere sample as five std140 vec4s at set 1
// binding 0 (sky+fogNear, fog+fogFar, sun+pad, direction+pad, ambient+pad);
// the unlit module keeps its original interface and SPIR-V.
// GLM-5.3-flash (T3 Code), worker N4.2 GLSL.
// Lit variant (objectNormal/viewDepth inputs, Atmosphere UBO, orderedDot3
// and normalized helpers, the irradiance/fog block) by GLM-5.3-flash (T3
// Code), worker N4.4 GLSL.
// Lit fog FXC-order revision by Gemini 4 Hydrogen (Medium) (T3 Code),
// worker N62Fog.
layout(location=0) in vec2 uv;
#ifdef LIT
layout(location=1) in vec3 objectNormal;
layout(location=2) in float viewDepth;
layout(set=1, binding=0, std140) uniform Atmosphere
{
    vec4 skyFogNear;    // level_view::Atmosphere: sky.xyz, fogNear
    vec4 fogFogFar;     // fog.xyz, fogFar
    vec4 sunPad;        // sun.xyz, padSun
    vec4 directionPad;  // direction.xyz, padDirection
    vec4 ambientPad;    // ambient.xyz, padAmbient
} atmosphere;
#endif
layout(push_constant) uniform Constants { mat4 vp; uint visual; uint material; uint kind; float scale; float alphaRef; } pc;
layout(set=0, binding=0) uniform sampler2D baseTexture;
layout(set=0, binding=1) uniform sampler2D maskTexture;
layout(set=0, binding=2) uniform sampler2D detailRTexture;
layout(set=0, binding=3) uniform sampler2D detailGTexture;
layout(set=0, binding=4) uniform sampler2D detailBTexture;
layout(set=0, binding=5) uniform sampler2D detailATexture;
layout(location=0) out uint visual;
layout(location=1) out vec4 renderColor;
layout(location=2) out vec4 displayColor;
#ifdef LIT
precise float orderedDot3(vec3 lhs, vec3 rhs)
{
    precise vec3 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumXYZ = sumXY + product.z;
    return sumXYZ;
}
precise vec3 normalized(vec3 value)
{
    precise float lengthSquared = orderedDot3(value, value);
    precise vec3 result = vec3(0.0, 1.0, 0.0);
    if (lengthSquared > 0.000000000001)
    {
        precise float inverseLength = inversesqrt(lengthSquared);
        result = value * inverseLength;
    }
    return result;
}
#endif
void main()
{
    vec4 base = texture(baseTexture, uv);
    precise vec4 color = base;
    if (pc.kind == 0u)
    {
        color = vec4(1.0, 0.0, 1.0, 1.0);
    }
    else if (pc.kind == 2u)
    {
        vec4 weights = texture(maskTexture, uv);
        precise float weight = weights.r + weights.g + weights.b + weights.a;
        precise vec2 detailUv = uv * pc.scale;
        vec4 detailR = texture(detailRTexture, detailUv);
        vec4 detailG = texture(detailGTexture, detailUv);
        vec4 detailB = texture(detailBTexture, detailUv);
        vec4 detailA = texture(detailATexture, detailUv);
        if (weight > 0.0)
        {
            precise vec4 detail = detailR * weights.r;
            detail += detailG * weights.g;
            detail += detailB * weights.b;
            detail += detailA * weights.a;
            precise vec3 terrainColor = 2.0 * base.rgb * (detail.rgb / weight);
            color.rgb = terrainColor;
            color.a = base.a;
        }
    }
    else if (pc.kind == 3u)
    {
        if (base.a - pc.alphaRef < 0.0)
            discard;
    }
#ifdef LIT
    // lit != 0u && kind != 0u: the diagnostic magenta of kind == 0 is never
    // lit. Everything below mirrors the HLSL statement for statement, with
    // saturate as clamp, rsqrt as inversesqrt and the final fog lerp written
    // in the explicit FXC order (delta = fog - litColor; scaled = fogFactor *
    // delta; litColor + scaled) instead of mix(), whose single FMix drifted
    // one code on two static geometry pixels.
    if (pc.kind != 0u)
    {
        precise vec3 normal = normalized(objectNormal);
        precise vec3 lightDirection = -normalized(atmosphere.directionPad.xyz);
        precise vec3 irradiance =
            clamp(0.35 + 2.0 * atmosphere.ambientPad.xyz
            + atmosphere.skyFogNear.xyz * (0.2 + 0.2 * clamp(normal.y, 0.0, 1.0))
            + atmosphere.sunPad.xyz * clamp(orderedDot3(normal, lightDirection), 0.0, 1.0), 0.0, 1.0);
        precise float fogFactor =
            clamp((viewDepth - atmosphere.skyFogNear.w) / (atmosphere.fogFogFar.w - atmosphere.skyFogNear.w), 0.0, 1.0);
        precise vec3 litColor = color.rgb * irradiance;
        precise vec3 delta = atmosphere.fogFogFar.xyz - litColor;
        precise vec3 scaled = fogFactor * delta;
        color.rgb = litColor + scaled;
    }
#endif
    visual = pc.visual + 1u;
    renderColor = vec4(color.rgb, 1.0);
    displayColor = vec4(color.rgb, 1.0);
}
