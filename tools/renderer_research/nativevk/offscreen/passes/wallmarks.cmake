# Wallmarks pass: drawing code from game/, the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/wallmarks.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/wallmarks.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "WALLMARKS_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/wallmarks_tolerance.txt\"")
# R4 reads the packed normal unswizzled: a vertex shader variant of the pinned one.
set(wallmark_spv "${CMAKE_CURRENT_BINARY_DIR}/wallmark_spv.h")
add_custom_command(OUTPUT "${wallmark_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_wallmarks.py "${CMAKE_CURRENT_BINARY_DIR}/n7_spv" "${wallmark_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_wallmarks.py" "${n7_spv}" VERBATIM)
target_sources(n7_offscreen PRIVATE "${wallmark_spv}")
set(runtime_spv "${CMAKE_CURRENT_BINARY_DIR}/runtime_spv.h")
add_custom_command(OUTPUT "${runtime_spv}"
    COMMAND "${Python3_EXECUTABLE}" -B compile_runtime.py "${runtime_spv}"
    WORKING_DIRECTORY "${game_root}"
    DEPENDS "${game_root}/compile_runtime.py" "${game_root}/runtime.hlsl" "${game_root}/compile_n7.py" VERBATIM)
target_sources(n7_offscreen PRIVATE "${runtime_spv}")
