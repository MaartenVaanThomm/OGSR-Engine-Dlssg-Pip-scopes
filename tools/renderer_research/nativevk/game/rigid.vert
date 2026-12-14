#version 450
// N6.1 rigid-body diagnostic vertex stage: exact mirror of VSMain in
// ogsr_engine/Include/level_rigid_shader.h (06b78850d).
// Gemini 4 Hydrogen (Medium), December 2026.
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(set=0, binding=0, std140) uniform RigidConstants
{
    mat4 vp;
    mat4 world;
    mat4 previous;
    uint id;
    uint pad0;
    uint pad1;
    uint pad2;
} ubo;
layout(location=0) out vec3 outNormal;
layout(location=1) out float outMotion;

precise float orderedDot3(vec3 lhs, vec3 rhs)
{
    precise vec3 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumXYZ = sumXY + product.z;
    return sumXYZ;
}

void main()
{
    precise vec4 worldPosition = ubo.world * vec4(position, 1.0);
    gl_Position = ubo.vp * worldPosition;
    precise vec4 previousPosition = ubo.previous * vec4(position, 1.0);
    precise vec3 delta = worldPosition.xyz - previousPosition.xyz;
    precise float motionSq = orderedDot3(delta, delta);
    precise float motionClamped = clamp(motionSq * 1024.0, 0.0, 1.0);
    outMotion = motionClamped;
    precise vec3 worldNormal = vec3(
        orderedDot3(normal, vec3(ubo.world[0][0], ubo.world[1][0], ubo.world[2][0])),
        orderedDot3(normal, vec3(ubo.world[0][1], ubo.world[1][1], ubo.world[2][1])),
        orderedDot3(normal, vec3(ubo.world[0][2], ubo.world[1][2], ubo.world[2][2])));
    outNormal = worldNormal;
}
