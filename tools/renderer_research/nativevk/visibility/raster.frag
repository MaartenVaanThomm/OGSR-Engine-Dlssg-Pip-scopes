#version 450
// Phase 4.2 box rasteriser, fragment stage: writes the integer leaf ID.
layout(location = 0) flat in uint inId;
layout(location = 0) out uint outColor;
void main() { outColor = inId; }
