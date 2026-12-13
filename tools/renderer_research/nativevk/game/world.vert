#version 450
// GPT-6.3 Astra (Codex). Column-major read transposes the engine row-major VP.
layout(location=0) in vec3 position;
layout(push_constant) uniform Constants { mat4 vp; uint visual; uint material; } pc;
layout(location=0) flat out uvec2 ids;
void main()
{
    gl_Position = pc.vp * vec4(position, 1.0);
    ids = uvec2(pc.visual, pc.material);
}
