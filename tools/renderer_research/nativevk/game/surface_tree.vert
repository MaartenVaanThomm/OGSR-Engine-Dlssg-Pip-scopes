#version 450
// Unlit static-tree surface vertex stage: exact mirror of VSTree in
// ogsr_engine/Include/level_surface_shader.h at 459263f0c (DX12 rail, unlit
// path; the foliage instance transform of visual types 7/11, no sky or
// lighting yet). Push constants and outputs follow the surface.vert
// convention: the host uploads the engine row-major view projection as 16
// raw floats and the column-major GLSL read transposes it, so pc.vp *
// position reproduces mul(float4(x, 1), vp) from the same 64 bytes, and
// locations 0..2 carry the same VSOutput fields (uv is VSOutput.texcoord,
// objectNormal is VSOutput.normal, viewDepth is gl_Position.w like
// VSOutput.viewDepth; the fragment consumes only uv, the rest wait for
// lighting). Inputs are the foliage tree layout from level_surface.h:
// location 0 float3 position, location 1 float4 normal, location 2 int4
// Short4 TEXCOORD0, locations 3..6 the per-instance float4 rows
// instance0..3. The normals keep the HLSL shape (the orderedDot3
// multiply-add sequence for the transformed normal rows and the 2 * basis
// - 1 unpack) so those NoContraction decorations survive. Tree precision
// hypothesis C (worker N43Precision): the three precise position dot()
// products of the accepted N4.3 tree stage are replaced by an explicit
// fused-multiply-add chain, per instance row the X product then
// fma(Y, y, ...) then fma(Z, z, ...) then the plain W add
// (fma(X, x, 0) is written as the X product because adding zero would be
// an extra rounding-free but non-dp4-shaped step), all precise, matching
// a fused dp4 evaluation of n4/N42-source/VSTree.asm; the vp matrix
// multiply, UV, normals, semantics and interface are unchanged from the
// accepted N4.3 tree stage.
// GLM-5.3-flash (T3 Code), worker N4.3 GLSL.
// Hypothesis C position arithmetic by GLM-5.3-flash (T3 Code), worker
// N43Precision.
layout(location=0) in vec3 position;
layout(location=1) in vec4 normal;
layout(location=2) in ivec4 texcoord;
layout(location=3) in vec4 instance0;
layout(location=4) in vec4 instance1;
layout(location=5) in vec4 instance2;
layout(location=6) in vec4 instance3;
layout(push_constant) uniform Constants { mat4 vp; uint visual; uint material; uint kind; float scale; float alphaRef; } pc;
layout(location=0) out vec2 uv;
layout(location=1) out vec3 objectNormal;
layout(location=2) out float viewDepth;
float orderedDot3(vec3 lhs, vec3 rhs)
{
    precise vec3 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumXYZ = sumXY + product.z;
    return sumXYZ;
}
void main()
{
    precise vec4 treePosition = vec4(position, 1.0);
    precise float row0X = instance0.x * treePosition.x;
    precise float row0XY = fma(instance0.y, treePosition.y, row0X);
    precise float row0XYZ = fma(instance0.z, treePosition.z, row0XY);
    precise float row0 = row0XYZ + instance0.w;
    precise float row1X = instance1.x * treePosition.x;
    precise float row1XY = fma(instance1.y, treePosition.y, row1X);
    precise float row1XYZ = fma(instance1.z, treePosition.z, row1XY);
    precise float row1 = row1XYZ + instance1.w;
    precise float row2X = instance2.x * treePosition.x;
    precise float row2XY = fma(instance2.y, treePosition.y, row2X);
    precise float row2XYZ = fma(instance2.z, treePosition.z, row2XY);
    precise float row2 = row2XYZ + instance2.w;
    precise vec3 instancePosition = vec3(row0, row1, row2);
    precise vec2 treeTexcoord = vec2(texcoord.xy) * instance3.xy;
    precise vec3 normal2 = 2.0 * normal.bgr - 1.0;
    gl_Position = pc.vp * vec4(instancePosition, 1.0);
    uv = treeTexcoord;
    objectNormal = vec3(
        orderedDot3(instance0.xyz, normal2),
        orderedDot3(instance1.xyz, normal2),
        orderedDot3(instance2.xyz, normal2));
    viewDepth = gl_Position.w;
}
