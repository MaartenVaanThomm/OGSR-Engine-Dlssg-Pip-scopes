#version 450
// N6.1 rigid-body diagnostic fragment stage: exact mirror of PSMain in
// ogsr_engine/Include/level_rigid_shader.h (06b78850d).
// Gemini 4 Hydrogen (Medium), December 2026.
layout(location=0) in vec3 inNormal;
layout(location=1) in float inMotion;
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
layout(location=0) out uint outId;
layout(location=1) out vec4 renderColor;
layout(location=2) out vec4 displayColor;

precise float orderedDot3(vec3 lhs, vec3 rhs)
{
    precise vec3 product = lhs * rhs;
    precise float sumXY = product.x + product.y;
    precise float sumXYZ = sumXY + product.z;
    return sumXYZ;
}

precise vec3 normalizedNormal(vec3 value)
{
    precise float lengthSquared = orderedDot3(value, value);
    precise vec3 result = vec3(0.0, 0.0, 1.0);
    if (lengthSquared > 0.000000000001)
    {
        precise float inverseLength = inversesqrt(lengthSquared);
        result = value * inverseLength;
    }
    return result;
}

void main()
{
    precise vec3 normal = normalizedNormal(inNormal);
    precise vec3 lightDirection = vec3(0.4472, 0.7155, 0.5367);
    precise float facing =
        clamp(orderedDot3(normal, lightDirection) * 0.5 + 0.5, 0.0, 1.0);
    precise vec3 base =
        mix(vec3(0.15, 0.30, 1.0), vec3(1.0, 1.0, 1.0), facing);
    precise vec3 color =
        mix(base, vec3(0.10, 1.0, 0.30), inMotion * 0.85);
    outId = ubo.id;
    renderColor = vec4(color, 1.0);
    displayColor = vec4(color, 1.0);
}
