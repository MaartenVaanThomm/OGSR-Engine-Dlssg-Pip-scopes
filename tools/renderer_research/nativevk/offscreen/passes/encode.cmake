# Scene encode pass: module and shader from game/, the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
set(encode_spv "${CMAKE_CURRENT_BINARY_DIR}/encode_spv.h")
add_custom_command(OUTPUT "${encode_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_encode.py "${encode_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_encode.py" "${game_root}/encode.hlsl" "${game_root}/compile_n7.py" VERBATIM)
target_sources(n7_offscreen PRIVATE "${game_root}/scene_encode.cpp" "${encode_spv}")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/encode.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "ENCODE_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/encode_tolerance.txt\"")
