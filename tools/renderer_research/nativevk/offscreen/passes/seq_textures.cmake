# .seq texture pass. Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
find_program(N7_GLSLC NAMES glslc HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
set(seq_spv "${CMAKE_CURRENT_BINARY_DIR}/seq_textures_spv.h")
add_custom_command(OUTPUT "${seq_spv}"
    COMMAND "${N7_GLSLC}" -mfmt=num -fshader-stage=compute "${CMAKE_CURRENT_LIST_DIR}/seq_textures.glsl" -o "${seq_spv}"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/seq_textures.glsl" VERBATIM)
target_sources(n7_offscreen PRIVATE "${seq_spv}")
