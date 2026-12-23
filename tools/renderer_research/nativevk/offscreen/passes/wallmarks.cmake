# Wallmarks pass: drawing code from game/, the tolerance file by path.
# Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
target_sources(n7_offscreen PRIVATE "${game_root}/wallmarks.cpp")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/passes/wallmarks.cpp" APPEND PROPERTY COMPILE_DEFINITIONS
    "WALLMARKS_TOLERANCE=\"${CMAKE_CURRENT_SOURCE_DIR}/passes/wallmarks_tolerance.txt\"")
