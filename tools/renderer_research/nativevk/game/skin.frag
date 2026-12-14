#version 450
// N6.2 skinned diagnostic fragment stage: exact mirror of PSMain in
// ogsr_engine/Include/level_skin_shader.h (070a99a90).
// Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 ordered FP32 tint arithmetic matching FXC PSMain — Gemini 4 Hydrogen (Medium), December 2026.
layout(location=0) in vec3 inNormal;
layout(location=1) in float inMotion;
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
    precise vec3 baseScaled = facing * vec3(0.0, 0.80, 0.45);
    precise vec3 base = baseScaled + vec3(1.0, 0.20, 0.55);
    precise float motionWeight = inMotion * 0.85;
    precise vec3 tintDelta = vec3(1.0, 0.55, 0.10) - base;
    precise vec3 tintScaled = motionWeight * tintDelta;
    precise vec3 color = base + tintScaled;
    outId = ubo.id;
    renderColor = vec4(color, 1.0);
    displayColor = vec4(color, 1.0);
}
