#version 450
// Sky fragment stage: exact mirror of PSSky in
// ogsr_engine/Include/level_surface_shader.h at 459263f0c. The engine
// uploads the row-major view projection as 16 raw floats and the
// column-major GLSL read transposes it, so the HLSL mathematical columns of
// mul(float4(...), vp) come out of the same 64 bytes as
// column0 = vec3(pc.vp[0][0], pc.vp[1][0], pc.vp[2][0]) and so on. The
// push-constant block is the unchanged 84-byte surface block (only vp is
// read here) and the atmosphere UBO is the exact 80-byte
// level_view::Atmosphere layout as five std140 vec4s at set 1 binding 0
// (sky+fogNear, fog+fogFar, sun+pad, direction+pad, ambient+pad). PSSky.asm
// (FXC 10.1 /Ges /O3) lowers cross(x, y) to two separate precise
// multiplies of the swizzled plane vectors and one precise subtract and
// lowers the fog gradient to four separate precise ops (mul 2*sky, sub
// 2*sky - fog, mul gradientFactor*delta, add fog + gradientFactor*delta),
// so the cross and the gradient are written out with the same swizzles and
// operation order instead of cross()/mix(), whose single instructions
// drifted one code on two of 587066 Cordon pixels. The ray reconstruction,
// orderedDot3, normalized and inversesqrt keep the DX12 ordered math,
// including pow(cosine, 128) and smoothstep(0.99992, 0.99997, cosine) for
// the sun disc. Outputs match surface.frag: location 0 the geometry id,
// always 0 for sky, locations 1..2 the rendered color vec4(color, 1.0) for
// the color and display attachments. No samplers and no discard: PSSky
// never clips.
// GLM-5.3-flash (T3 Code), worker N4.4 GLSL.
// Cross/gradient FXC-order revision by GLM-5.3-flash (T3 Code), worker
// N4.4 Sky.
layout(location=0) in vec2 ndc;
layout(push_constant) uniform Constants { mat4 vp; uint visual; uint material; uint kind; float scale; float alphaRef; } pc;
layout(set=1, binding=0, std140) uniform Atmosphere
{
    vec4 skyFogNear;    // level_view::Atmosphere: sky.xyz, fogNear
    vec4 fogFogFar;     // fog.xyz, fogFar
    vec4 sunPad;        // sun.xyz, padSun
    vec4 directionPad;  // direction.xyz, padDirection
    vec4 ambientPad;    // ambient.xyz, padAmbient
} atmosphere;
layout(location=0) out uint visual;
layout(location=1) out vec4 renderColor;
layout(location=2) out vec4 displayColor;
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
void main()
{
    precise vec3 column0 = vec3(pc.vp[0][0], pc.vp[1][0], pc.vp[2][0]);
    precise vec3 column1 = vec3(pc.vp[0][1], pc.vp[1][1], pc.vp[2][1]);
    precise vec3 column3 = vec3(pc.vp[0][3], pc.vp[1][3], pc.vp[2][3]);
    precise vec3 x = column0 - ndc.x * column3;
    precise vec3 y = column1 - ndc.y * column3;
    precise vec3 crossA = x.yzx * y.zxy;
    precise vec3 crossB = x.zxy * y.yzx;
    precise vec3 ray = normalized(crossA - crossB);
    if (orderedDot3(ray, column3) < 0.0)
        ray = -ray;
    precise vec3 lightDirection = -normalized(atmosphere.directionPad.xyz);
    precise float gradientFactor = clamp(0.20 + 1.6 * ray.y, 0.0, 1.0);
    precise vec3 delta = 2.0 * atmosphere.skyFogNear.xyz - atmosphere.fogFogFar.xyz;
    precise vec3 gradient = atmosphere.fogFogFar.xyz + gradientFactor * delta;
    precise float cosine = clamp(orderedDot3(ray, lightDirection), 0.0, 1.0);
    precise vec3 color =
        clamp(gradient + atmosphere.sunPad.xyz
        * (0.25 * pow(cosine, 128.0) + smoothstep(0.99992, 0.99997, cosine)), 0.0, 1.0);
    visual = 0u;
    renderColor = vec4(color, 1.0);
    displayColor = vec4(color, 1.0);
}
