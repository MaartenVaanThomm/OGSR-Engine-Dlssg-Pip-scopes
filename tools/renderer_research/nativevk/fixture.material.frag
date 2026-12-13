#version 450
layout(set=0,binding=0,std140) uniform Constants { mat4 world; mat4 view; vec4 unused; uint id; uint material; } c;
layout(set=0,binding=1,std140) uniform Material { vec4 albedo; } materials[2];
layout(location=0) out vec4 color;
layout(location=1) out uint id;
void main() { color = materials[c.material].albedo; id = c.id; }
