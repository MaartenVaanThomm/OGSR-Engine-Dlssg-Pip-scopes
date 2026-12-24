# Forward pass: drawing code and shader from game/, the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set(forward_spv "${CMAKE_CURRENT_BINARY_DIR}/forward_spv.h")
add_custom_command(OUTPUT "${forward_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_forward.py "${forward_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_forward.py" "${game_root}/forward.hlsl" "${game_root}/compile_n7.py" VERBATIM)
target_sources(n7_offscreen PRIVATE "${game_root}/forward.cpp" "${forward_spv}")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/forward.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "FORWARD_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/forward_tolerance.txt\"")
