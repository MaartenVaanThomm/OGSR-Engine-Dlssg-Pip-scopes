# Grass pass: drawing code from game/, the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/grass.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/grass.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "GRASS_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/grass_tolerance.txt\"")
