#version 450
// N6.3 flat HUD composition vertex shader — Gemini 4 Hydrogen (Medium), December 2026.
// Matches level_ui_shader.h VSMain with full Vulkan negative-height viewport.
// Vertex stride 20: position vec2 @0, color R8G8B8A8_UNORM @8, uv vec2 @12.

layout(location = 0) in vec2 position;
layout(location = 1) in vec4 color;
layout(location = 2) in vec2 uv;

layout(push_constant, std430) uniform UiConstants {
    vec2 invSize;
    uint role;
    uint pad;
} pc;

layout(location = 0) out vec4 outColor;
layout(location = 1) out vec2 outUv;

void main()
{
    vec2 xy = (position + 0.5) * pc.invSize * 2.0 - 1.0;
    gl_Position = vec4(xy.x, -xy.y, 0.0001, 0.9999);
    outColor = color.bgra;
    outUv = uv;
}
