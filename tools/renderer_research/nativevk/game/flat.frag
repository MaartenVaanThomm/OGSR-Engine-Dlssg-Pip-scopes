#version 450
// N6.3 flat HUD composition fragment shader — Gemini 4 Hydrogen (Medium), December 2026.
// Matches level_ui_shader.h PSMain for all six level_ui::Role values (1..6).
// No alpha discard, no exposure/transfer, no premultiplication.

layout(location = 0) in vec4 inColor;
layout(location = 1) in vec2 inUv;

layout(push_constant, std430) uniform UiConstants {
    vec2 invSize;
    uint role;
    uint pad;
} pc;

layout(set = 0, binding = 0) uniform sampler2D tex0;

layout(location = 0) out vec4 fragColor;

void main()
{
    vec4 tex = texture(tex0, inUv);
    if (pc.role == 1u) {
        fragColor = tex * inColor;
        return;
    }
    if (pc.role == 2u) {
        fragColor = vec4(inColor.rgb, tex.a * inColor.a);
        return;
    }
    if (pc.role == 3u) {
        fragColor = vec4(tex.rgb, 1.0 - tex.a);
        return;
    }
    if (pc.role == 4u) {
        fragColor = inColor;
        return;
    }
    if (pc.role == 5u) {
        float y = tex.z;
        float u = tex.y;
        float v = tex.x;
        float c = 1.16406;
        vec3 rgb = vec3(c, c, c) * y
            + vec3(0.0, -0.390625, 2.01562) * u
            + vec3(1.59765, -0.8125, 0.0) * v
            + vec3(-0.86961, 0.53076, -1.0786);
        fragColor = vec4(rgb, inColor.a);
        return;
    }
    if (pc.role == 6u) {
        fragColor = tex * inColor;
        return;
    }
    fragColor = vec4(0.0, 0.0, 0.0, 0.0);
}
