#version 450
// Unlit static surface fragment stage: exact mirror of PSMain in
// ogsr_engine/Include/level_surface_shader.h at 459263f0c with lit == 0
// (no tree, sky or lighting yet). Kind follows level_surface.h: Diagnostic 0
// is solid magenta, Base 1 passes the albedo through, Terrain 2 blends the
// mask weights over the four detail channels with the DX12 ordered math
// (r+g+b+a weight, R G B A accumulation, 2 * base * detail / weight), Cutout
// 3 alpha-tests base.a against alphaRef like clip(). Set 0 bindings 0..5 are
// combined image samplers in Binding.images order: base, mask, detail R, G,
// B, A. Outputs: location 0 geometry id visual+1, location 1 the rendered
// color vec4(color.rgb, 1.0) that the N4.2 color attachment consumes (not
// the N3 packed material word, which stays world.frag-only), location 2 the
// identical rendered display color with alpha 1 instead of the N3
// display-only hash.
// GLM-5.3-flash (T3 Code), worker N4.2 GLSL.
layout(location=0) in vec2 uv;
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
    visual = pc.visual + 1u;
    renderColor = vec4(color.rgb, 1.0);
    displayColor = vec4(color.rgb, 1.0);
}
