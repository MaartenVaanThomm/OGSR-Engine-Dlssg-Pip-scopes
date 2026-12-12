#version 450
layout(set=0,binding=0,std140) uniform Constants { mat4 world; mat4 view; vec4 color; uint id; } c;
layout(location=0) out vec4 color;
layout(location=1) out uint id;
void main() { color = c.color; id = c.id; }
