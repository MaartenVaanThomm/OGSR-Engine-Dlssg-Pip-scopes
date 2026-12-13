#version 450
// GPT-6.3 Astra (Codex). First two outputs match level_diagnostic_shader.h at ad9dcf4b0.
layout(location=0) flat in uvec2 ids;
layout(location=0) out uint visual;
layout(location=1) out vec4 material;
layout(location=2) out vec4 displayColor;
void main()
{
    visual = ids.x + 1u;
    material = unpackUnorm4x8(ids.y | 0xff000000u);
    // Display-only false colours make adjacent IDs distinguishable.
    displayColor = vec4(0.18 + 0.8 * unpackUnorm4x8(visual * 2654435761u).rgb, 1.0);
}
