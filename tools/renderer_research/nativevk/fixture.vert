#version 450
layout(location=0) in vec3 position;
layout(set=0,binding=0,std140) uniform Constants { mat4 world; mat4 view; vec4 color; uint id; } c;
void main() { gl_Position = c.view * c.world * vec4(position, 1.0); }
