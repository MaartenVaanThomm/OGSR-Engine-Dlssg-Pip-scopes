#version 450
// Sky triangle vertex stage: exact mirror of VSSky in
// ogsr_engine/Include/level_surface_shader.h at 459263f0c. SV_VertexID
// becomes gl_VertexIndex (0..2) and the three NDC corner positions are
// unchanged (-1,-1) (3,-1) (-1,3); the host renders the sky with a
// negative-height viewport like the DX12 path, so no sign flip is added
// here. Output location 0 carries the flat NDC pair to the sky fragment;
// no attributes, push constants or descriptors are read.
// GLM-5.3-flash (T3 Code), worker N4.4 GLSL.
layout(location=0) out vec2 ndc;
void main()
{
    vec2 corner;
    if (gl_VertexIndex == 0)
        corner = vec2(-1.0, -1.0);
    else if (gl_VertexIndex == 1)
        corner = vec2(3.0, -1.0);
    else
        corner = vec2(-1.0, 3.0);
    gl_Position = vec4(corner, 0.0, 1.0);
    ndc = corner;
}
