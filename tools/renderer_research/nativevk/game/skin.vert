#version 450
// N6.2 skinned diagnostic vertex stage: exact mirror of VSMain in
// ogsr_engine/Include/level_skin_shader.h (070a99a90).
// Gemini 4 Hydrogen (Medium), December 2026.
// N62Precision alternative B: explicit precise FXC row-by-row world and
// previous transforms — Gemini 4 Hydrogen (Medium), December 2026.
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in uvec4 joints;
layout(location=3) in vec4 weights;
layout(set=0, binding=0, std140) uniform SkinConstants
{
    mat4 vp;
    mat4 world;
    mat4 previous;
    uint id;
    uint pad0;
    uint pad1;
    uint pad2;
} ubo;
layout(set=0, binding=1, std140) uniform SkinPalettes
{
    vec4 current[384];
    vec4 previousPalette[384];
} palettes;
layout(location=0) out vec3 outNormal;
layout(location=1) out float outMotion;

precise float orderedDot3(vec3 lhs, vec3 rhs)
{
    precise vec3 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumXYZ = sumXY + product.z;
    return sumXYZ;
}

precise float orderedDot4(vec4 lhs, vec4 rhs)
{
    precise vec4 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumZW = product.z + product.w;
    precise float sumXYZW = sumXY + sumZW;
    return sumXYZW;
}

void main()
{
    precise vec4 pin = vec4(position, 1.0);
    precise vec4 nin = vec4(normal, 0.0);
    precise vec3 skinned = vec3(0.0, 0.0, 0.0);
    precise vec3 skinnedPrevious = vec3(0.0, 0.0, 0.0);
    precise vec3 skinnedNormal = vec3(0.0, 0.0, 0.0);
    for (uint k = 0u; k < 4u; ++k)
    {
        uint bone = joints[k];
        float weight = weights[k];
        uint base = bone * 3u;
        precise vec3 curRow = vec3(
            orderedDot4(pin, palettes.current[base]),
            orderedDot4(pin, palettes.current[base + 1u]),
            orderedDot4(pin, palettes.current[base + 2u]));
        skinned += weight * curRow;
        precise vec3 prevRow = vec3(
            orderedDot4(pin, palettes.previousPalette[base]),
            orderedDot4(pin, palettes.previousPalette[base + 1u]),
            orderedDot4(pin, palettes.previousPalette[base + 2u]));
        skinnedPrevious += weight * prevRow;
        precise vec3 normRow = vec3(
            orderedDot4(nin, palettes.current[base]),
            orderedDot4(nin, palettes.current[base + 1u]),
            orderedDot4(nin, palettes.current[base + 2u]));
        skinnedNormal += weight * normRow;
    }
    precise vec4 worldX = skinned.x * ubo.world[0];
    precise vec4 worldY = skinned.y * ubo.world[1];
    precise vec4 worldZ = skinned.z * ubo.world[2];
    precise vec4 worldXY = worldX + worldY;
    precise vec4 worldXYZ = worldXY + worldZ;
    precise vec4 worldPosition = worldXYZ + ubo.world[3];
    gl_Position = ubo.vp * worldPosition;
    precise vec4 prevX = skinnedPrevious.x * ubo.previous[0];
    precise vec4 prevY = skinnedPrevious.y * ubo.previous[1];
    precise vec4 prevZ = skinnedPrevious.z * ubo.previous[2];
    precise vec4 prevXY = prevX + prevY;
    precise vec4 prevXYZ = prevXY + prevZ;
    precise vec4 previousPosition = prevXYZ + ubo.previous[3];
    precise vec3 delta = worldPosition.xyz - previousPosition.xyz;
    precise float motionSq = orderedDot3(delta, delta);
    precise float motionClamped = clamp(motionSq * 1024.0, 0.0, 1.0);
    outMotion = motionClamped;
    precise vec3 worldNormal = vec3(
        orderedDot3(skinnedNormal, vec3(ubo.world[0][0], ubo.world[1][0], ubo.world[2][0])),
        orderedDot3(skinnedNormal, vec3(ubo.world[0][1], ubo.world[1][1], ubo.world[2][1])),
        orderedDot3(skinnedNormal, vec3(ubo.world[0][2], ubo.world[1][2], ubo.world[2][2])));
    outNormal = worldNormal;
}
