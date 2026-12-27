// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#version 450
layout(local_size_x = 1) in;
layout(set = 0, binding = 0) uniform sampler2D frame;
layout(set = 0, binding = 1) buffer Out { vec4 texel; };
void main() { texel = textureLod(frame, vec2(0.5), 0.0); }
