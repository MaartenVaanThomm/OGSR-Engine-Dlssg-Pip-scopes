#version 450
// Unlit static surface vertex stage: exact mirror of VSMain in
// ogsr_engine/Include/level_surface_shader.h at 459263f0c (DX12 rail, unlit
// path; no tree, sky or lighting yet). Push constants follow the N3
// world.vert convention: the host uploads the engine row-major view
// projection as 16 raw floats and the column-major GLSL read transposes it,
// so pc.vp * position reproduces mul(float4(position, 1), vp) from the same
// 64 bytes. Inputs are the portable 32-byte level layout: location 0 float3
// position, locations 1..3 Color4x8 normal/tangent/binormal bound UNORM by
// the pipeline, location 4 Short2 texcoord as ivec2. Outputs carry the DX12
// VSOutput fields: uv is VSOutput.texcoord, objectNormal is VSOutput.normal
// and viewDepth is VSOutput.viewDepth (gl_Position.w); the unlit fragment
// consumes only uv, the rest wait for lighting.
// GLM-5.3-flash (T3 Code), worker N4.2 GLSL.
layout(location=0) in vec3 position;
layout(location=1) in vec4 normal;
layout(location=2) in vec4 tangent;
layout(location=3) in vec4 binormal;
layout(location=4) in ivec2 texcoord;
layout(push_constant) uniform Constants { mat4 vp; uint visual; uint material; uint kind; float scale; float alphaRef; } pc;
layout(location=0) out vec2 uv;
layout(location=1) out vec3 objectNormal;
layout(location=2) out float viewDepth;
void main()
{
    gl_Position = pc.vp * vec4(position, 1.0);
    uv = (vec2(texcoord) + vec2(tangent.w, binormal.w)) / 1024.0;
    precise vec3 normal2 = 2.0 * normal.bgr - 1.0;
    objectNormal = normal2;
    viewDepth = gl_Position.w;
}
