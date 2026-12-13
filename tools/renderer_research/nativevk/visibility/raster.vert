#version 450
// Phase 4.2 box rasteriser, vertex stage. Author: Claude Sonnet 5.5 (Claude Code).
// gl_VertexIndex includes the draw's vertexOffset, so leaf = gl_VertexIndex / 8
// and corner = gl_VertexIndex % 8 (the 36 indices only address 0..7).
layout(row_major, std140, binding = 0) uniform Camera {
    mat4 pipView; mat4 pipProj; mat4 mainView; mat4 mainProj;
    uint count; uint pad0; uint pad1; uint pad2;
} cam;
layout(std430, binding = 1) readonly buffer Leaves { uint w[]; } leaves;
layout(push_constant) uniform Push { uint view; uint swapViews; } pc;
layout(location = 0) flat out uint outId;
void main() {
    uint leaf = uint(gl_VertexIndex) / 8u, corner = uint(gl_VertexIndex) % 8u;
    uint base = leaf * 7u;
    vec3 lo = vec3(uintBitsToFloat(leaves.w[base + 1u]), uintBitsToFloat(leaves.w[base + 2u]), uintBitsToFloat(leaves.w[base + 3u]));
    vec3 hi = vec3(uintBitsToFloat(leaves.w[base + 4u]), uintBitsToFloat(leaves.w[base + 5u]), uintBitsToFloat(leaves.w[base + 6u]));
    vec3 p = vec3((corner & 1u) != 0u ? hi.x : lo.x, (corner & 2u) != 0u ? hi.y : lo.y, (corner & 4u) != 0u ? hi.z : lo.z);
    // Row vectors, as in the compute shader: clip = (p, 1) * view * proj.
    gl_Position = pc.view == 0u ? vec4(p, 1.0) * cam.pipView * cam.pipProj
                                : vec4(p, 1.0) * cam.mainView * cam.mainProj;
    outId = leaves.w[base];
}
